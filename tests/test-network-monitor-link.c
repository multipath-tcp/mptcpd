// SPDX-License-Identifier: BSD-3-Clause
/**
 * @file test-network-monitor-link.c
 *
 * @brief Unit tests for link removal vs RTM_DELADDR ordering.
 *
 * Copyright (c) 2026
 */

#include "network_monitor.c"

#undef NDEBUG
#include <assert.h>


#define MAX_EVENTS 16

enum test_event_kind
{
        EV_NEW_IF,
        EV_UPDATE_IF,
        EV_DEL_IF,
        EV_NEW_ADDR,
        EV_DEL_ADDR,
};

struct test_event
{
        enum test_event_kind kind;
        int ifindex;
        unsigned int addrs_len;
        unsigned int flags;
        char addr[INET6_ADDRSTRLEN];
};

struct test_event_log
{
        struct test_event events[MAX_EVENTS];
        size_t count;
};

struct test_rtm_msg
{
        _Alignas(NLMSG_ALIGNTO) unsigned char raw[512];
        size_t len;
};

static void format_sa(struct sockaddr const *sa, char *out, size_t size)
{
        void const *src;

        if (sa->sa_family == AF_INET)
                src = &((struct sockaddr_in const *) sa)->sin_addr;
        else
                src = &((struct sockaddr_in6 const *) sa)->sin6_addr;

        assert(inet_ntop(sa->sa_family, src, out, (socklen_t) size) != NULL);
}

static void record_event(struct test_event_log *log,
                         enum test_event_kind kind,
                         struct mptcpd_interface const *i,
                         struct sockaddr const *sa)
{
        assert(log->count < MAX_EVENTS);
        struct test_event *const ev = &log->events[log->count++];
        memset(ev, 0, sizeof(*ev));
        ev->kind = kind;
        ev->ifindex = i->index;
        ev->addrs_len = l_queue_length(i->addrs);
        ev->flags = i->flags;

        if (sa != NULL)
                format_sa(sa, ev->addr, sizeof(ev->addr));
}

static void on_new_if(struct mptcpd_interface const *i, void *user_data)
{
        record_event(user_data, EV_NEW_IF, i, NULL);
}

static void on_update_if(struct mptcpd_interface const *i, void *user_data)
{
        record_event(user_data, EV_UPDATE_IF, i, NULL);
}

static void on_del_if(struct mptcpd_interface const *i, void *user_data)
{
        record_event(user_data, EV_DEL_IF, i, NULL);
}

static void on_new_addr(struct mptcpd_interface const *i,
                        struct sockaddr const *sa,
                        void *user_data)
{
        record_event(user_data, EV_NEW_ADDR, i, sa);
}

static void on_del_addr(struct mptcpd_interface const *i,
                        struct sockaddr const *sa,
                        void *user_data)
{
        record_event(user_data, EV_DEL_ADDR, i, sa);
}

static void init_nm(struct mptcpd_nm *nm, struct test_event_log *log)
{
        static struct mptcpd_nm_ops const ops = {
                .new_interface    = on_new_if,
                .update_interface = on_update_if,
                .delete_interface = on_del_if,
                .new_address      = on_new_addr,
                .delete_address   = on_del_addr,
        };

        memset(nm, 0, sizeof(*nm));
        memset(log, 0, sizeof(*log));
        nm->interfaces = l_queue_new();
        nm->ops = l_queue_new();
        assert(mptcpd_nm_register_ops(nm, &ops, log));
}

static void destroy_nm(struct mptcpd_nm *nm)
{
        l_queue_destroy(nm->ops, l_free);
        l_queue_destroy(nm->interfaces, mptcpd_interface_destroy);
}

static void add_attr(struct test_rtm_msg *msg,
                     unsigned short type,
                     void const *data,
                     size_t len)
{
        size_t const space = RTA_SPACE(len);
        assert(msg->len + space <= sizeof(msg->raw));

        struct rtattr *const rta = (struct rtattr *) (msg->raw + msg->len);
        rta->rta_type = type;
        rta->rta_len = (unsigned short) RTA_LENGTH(len);

        if (len > 0)
                memcpy(RTA_DATA(rta), data, len);

        msg->len += space;
}

static void send_link(struct mptcpd_nm *nm,
                      uint16_t type,
                      int ifindex,
                      unsigned int flags,
                      char const *ifname)
{
        struct test_rtm_msg msg;
        memset(&msg, 0, sizeof(msg));

        struct ifinfomsg *const ifi = (struct ifinfomsg *) msg.raw;
        ifi->ifi_family = AF_UNSPEC;
        ifi->ifi_index = ifindex;
        ifi->ifi_flags = flags;
        msg.len = NLMSG_ALIGN(sizeof(*ifi));

        if (ifname != NULL)
                add_attr(&msg, IFLA_IFNAME, ifname, strlen(ifname) + 1);

        handle_link(type, msg.raw, (uint32_t) msg.len, nm);
}

static void send_addr4(struct mptcpd_nm *nm,
                       uint16_t type,
                       int ifindex,
                       char const *ip)
{
        struct in_addr addr;
        assert(inet_pton(AF_INET, ip, &addr) == 1);

        struct test_rtm_msg msg;
        memset(&msg, 0, sizeof(msg));

        struct ifaddrmsg *const ifa = (struct ifaddrmsg *) msg.raw;
        ifa->ifa_family = AF_INET;
        ifa->ifa_prefixlen = 24;
        ifa->ifa_scope = RT_SCOPE_UNIVERSE;
        ifa->ifa_index = (uint32_t) ifindex;
        msg.len = NLMSG_ALIGN(sizeof(*ifa));

        add_attr(&msg, IFA_ADDRESS, &addr, sizeof(addr));
        handle_ifaddr(type, msg.raw, (uint32_t) msg.len, nm);
}

static void send_addr6(struct mptcpd_nm *nm,
                       uint16_t type,
                       int ifindex,
                       char const *ip)
{
        struct in6_addr addr;
        assert(inet_pton(AF_INET6, ip, &addr) == 1);

        struct test_rtm_msg msg;
        memset(&msg, 0, sizeof(msg));

        struct ifaddrmsg *const ifa = (struct ifaddrmsg *) msg.raw;
        ifa->ifa_family = AF_INET6;
        ifa->ifa_prefixlen = 64;
        ifa->ifa_scope = RT_SCOPE_UNIVERSE;
        ifa->ifa_index = (uint32_t) ifindex;
        msg.len = NLMSG_ALIGN(sizeof(*ifa));

        add_attr(&msg, IFA_ADDRESS, &addr, sizeof(addr));
        handle_ifaddr(type, msg.raw, (uint32_t) msg.len, nm);
}

static void test_nocarrier_before_deladdr(void)
{
        static unsigned int const up_running =
                IFF_BROADCAST | IFF_MULTICAST | IFF_UP | IFF_RUNNING;
        static unsigned int const no_carrier =
                IFF_BROADCAST | IFF_MULTICAST | IFF_UP;

        struct mptcpd_nm nm;
        struct test_event_log log;
        init_nm(&nm, &log);

        send_link(&nm, RTM_NEWLINK, 4, up_running, "lan1");
        send_addr4(&nm, RTM_NEWADDR, 4, "198.51.100.134");
        send_addr6(&nm, RTM_NEWADDR, 4, "2001:db8::134");
        assert(log.count == 3);

        log.count = 0;

        // Exact #334 sequence: RTM_NEWLINK (NO-CARRIER) precedes RTM_DELADDR.
        send_link(&nm, RTM_NEWLINK, 4, no_carrier, "lan1");
        assert(l_queue_isempty(nm.interfaces));
        assert(log.count == 3);

        assert(log.events[0].kind == EV_DEL_ADDR);
        assert(log.events[0].ifindex == 4);
        assert(strcmp(log.events[0].addr, "198.51.100.134") == 0);
        assert(log.events[0].addrs_len == 1);

        assert(log.events[1].kind == EV_DEL_ADDR);
        assert(log.events[1].ifindex == 4);
        assert(strcmp(log.events[1].addr, "2001:db8::134") == 0);
        assert(log.events[1].addrs_len == 0);

        assert(log.events[2].kind == EV_DEL_IF);
        assert(log.events[2].ifindex == 4);
        assert(log.events[2].addrs_len == 0);
        assert((log.events[2].flags & (IFF_UP | IFF_RUNNING))
               == (IFF_UP | IFF_RUNNING));

        // Subsequent RTM_DELADDR must not emit duplicate delete_address events.
        send_addr4(&nm, RTM_DELADDR, 4, "198.51.100.134");
        send_addr6(&nm, RTM_DELADDR, 4, "2001:db8::134");
        assert(log.count == 3);

        destroy_nm(&nm);
}

static void test_dellink_before_deladdr(void)
{
        static unsigned int const up_running =
                IFF_BROADCAST | IFF_MULTICAST | IFF_UP | IFF_RUNNING;

        struct mptcpd_nm nm;
        struct test_event_log log;
        init_nm(&nm, &log);

        send_link(&nm, RTM_NEWLINK, 5, up_running, "usb0");
        send_addr4(&nm, RTM_NEWADDR, 5, "192.0.2.10");
        log.count = 0;

        send_link(&nm, RTM_DELLINK, 5, 0, "usb0");
        assert(l_queue_isempty(nm.interfaces));
        assert(log.count == 2);
        assert(log.events[0].kind == EV_DEL_ADDR);
        assert(strcmp(log.events[0].addr, "192.0.2.10") == 0);
        assert(log.events[1].kind == EV_DEL_IF);
        assert(log.events[1].addrs_len == 0);

        send_addr4(&nm, RTM_DELADDR, 5, "192.0.2.10");
        assert(log.count == 2);

        destroy_nm(&nm);
}

static void test_ifdown_deladdr_before_down(void)
{
        static unsigned int const up_running =
                IFF_BROADCAST | IFF_MULTICAST | IFF_UP | IFF_RUNNING;
        static unsigned int const admin_down =
                IFF_BROADCAST | IFF_MULTICAST;

        struct mptcpd_nm nm;
        struct test_event_log log;
        init_nm(&nm, &log);

        send_link(&nm, RTM_NEWLINK, 3, up_running, "wan");
        send_addr4(&nm, RTM_NEWADDR, 3, "203.0.113.210");
        log.count = 0;

        send_addr4(&nm, RTM_DELADDR, 3, "203.0.113.210");
        send_link(&nm, RTM_NEWLINK, 3, admin_down, "wan");
        assert(log.count == 2);
        assert(log.events[0].kind == EV_DEL_ADDR);
        assert(strcmp(log.events[0].addr, "203.0.113.210") == 0);
        assert(log.events[1].kind == EV_DEL_IF);
        assert(log.events[1].addrs_len == 0);

        destroy_nm(&nm);
}

static void test_nocarrier_replug_readd(void)
{
        static unsigned int const up_running =
                IFF_BROADCAST | IFF_MULTICAST | IFF_UP | IFF_RUNNING;
        static unsigned int const no_carrier =
                IFF_BROADCAST | IFF_MULTICAST | IFF_UP;

        struct mptcpd_nm nm;
        struct test_event_log log;
        init_nm(&nm, &log);

        send_link(&nm, RTM_NEWLINK, 4, up_running, "lan1");
        send_addr4(&nm, RTM_NEWADDR, 4, "198.51.100.134");
        send_link(&nm, RTM_NEWLINK, 4, no_carrier, "lan1");
        send_addr4(&nm, RTM_DELADDR, 4, "198.51.100.134");
        log.count = 0;

        send_link(&nm, RTM_NEWLINK, 4, up_running, "lan1");
        send_addr4(&nm, RTM_NEWADDR, 4, "198.51.100.134");
        assert(log.count == 2);
        assert(log.events[0].kind == EV_NEW_IF);
        assert(log.events[1].kind == EV_NEW_ADDR);
        assert(strcmp(log.events[1].addr, "198.51.100.134") == 0);

        destroy_nm(&nm);
}

static void test_unmonitored_nocarrier_noop(void)
{
        struct mptcpd_nm nm;
        struct test_event_log log;
        init_nm(&nm, &log);

        send_link(&nm, RTM_NEWLINK, 99, IFF_UP, "eth99");
        assert(log.count == 0);

        destroy_nm(&nm);
}

static void test_route_check_pending_refcount(void)
{
        static unsigned int const up_running =
                IFF_BROADCAST | IFF_MULTICAST | IFF_UP | IFF_RUNNING;
        static unsigned int const no_carrier =
                IFF_BROADCAST | IFF_MULTICAST | IFF_UP;

        struct mptcpd_nm nm;
        struct test_event_log log;
        init_nm(&nm, &log);

        send_link(&nm, RTM_NEWLINK, 6, up_running, "lan2");
        send_addr4(&nm, RTM_NEWADDR, 6, "198.51.100.42");

        struct mptcpd_interface *const iface =
                l_queue_peek_head(nm.interfaces);
        assert(iface != NULL);
        struct nm_addr_info *const ai = l_queue_peek_head(iface->addrs);
        assert(ai != NULL);
        assert(ai->count == 1);

        // Hold an extra reference simulating in-flight check_default_route().
        mptcpd_addr_get(ai);
        assert(ai->count == 2);
        log.count = 0;

        send_link(&nm, RTM_NEWLINK, 6, no_carrier, "lan2");
        assert(log.count == 2);
        assert(log.events[0].kind == EV_DEL_ADDR);
        assert(strcmp(log.events[0].addr, "198.51.100.42") == 0);
        assert(log.events[1].kind == EV_DEL_IF);
        assert(ai->count == 1);

        mptcpd_addr_put(ai);
        destroy_nm(&nm);
}

int main(void)
{
        test_nocarrier_before_deladdr();
        test_dellink_before_deladdr();
        test_ifdown_deladdr_before_down();
        test_nocarrier_replug_readd();
        test_unmonitored_nocarrier_noop();
        test_route_check_pending_refcount();

        return 0;
}


/*
  Local Variables:
  c-file-style: "linux"
  End:
*/
