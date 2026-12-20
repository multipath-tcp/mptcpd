// SPDX-License-Identifier: BSD-3-Clause
/**
 * @file test-network-monitor-ifaddr.c
 *
 * @brief Unit tests for rtnetlink IFA_LOCAL / IFA_ADDRESS selection.
 *
 * Copyright (c) 2026
 */

#include "network_monitor.c"

#undef NDEBUG
#include <assert.h>


struct test_ifaddr_msg
{
        _Alignas(NLMSG_ALIGNTO) unsigned char raw[512];
        size_t len;
};

struct capture_state
{
        int calls;
        sa_family_t family;
        char addr[INET6_ADDRSTRLEN];
};

struct nm_event_capture
{
        int new_calls;
        int del_calls;
        char last_new[INET6_ADDRSTRLEN];
        char last_del[INET6_ADDRSTRLEN];
};

static void msg_init(struct test_ifaddr_msg *msg,
                     sa_family_t family,
                     int ifindex,
                     uint8_t scope)
{
        memset(msg, 0, sizeof(*msg));

        struct ifaddrmsg *const ifa = (struct ifaddrmsg *) msg->raw;
        ifa->ifa_family = (unsigned char) family;
        ifa->ifa_prefixlen = family == AF_INET ? 32 : 128;
        ifa->ifa_scope = scope;
        ifa->ifa_index = (uint32_t) ifindex;

        msg->len = NLMSG_ALIGN(sizeof(*ifa));
}

static void msg_add_attr(struct test_ifaddr_msg *msg,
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

static void capture_handler(struct mptcpd_nm *nm,
                            struct mptcpd_interface *interface,
                            struct mptcpd_rtm_addr const *rtm_addr)
{
        (void) interface;

        struct capture_state *const state = (struct capture_state *) nm;
        ++state->calls;
        state->family = rtm_addr->ifa->ifa_family;

        assert(inet_ntop(state->family,
                         rtm_addr->addr,
                         state->addr,
                         sizeof(state->addr)) != NULL);
}

static void run_foreach_case(unsigned int if_flags,
                             sa_family_t family,
                             struct test_ifaddr_msg const *msg,
                             int expected_calls,
                             char const *expected_addr)
{
        struct mptcpd_interface iface = {
                .index = 7,
                .flags = if_flags,
        };
        struct capture_state state = { 0 };

        foreach_ifaddr((struct ifaddrmsg const *) msg->raw,
                       (uint32_t) msg->len,
                       (struct mptcpd_nm *) &state,
                       &iface,
                       capture_handler);

        assert(state.calls == expected_calls);

        if (expected_calls > 0) {
                assert(state.family == family);
                assert(strcmp(state.addr, expected_addr) == 0);
        }
}

static void test_ptp_ipv4_addr_before_local(void const *test_data)
{
        (void) test_data;

        struct in_addr peer, local;
        assert(inet_pton(AF_INET, "192.0.2.254", &peer) == 1);
        assert(inet_pton(AF_INET, "192.0.2.1", &local) == 1);

        struct test_ifaddr_msg msg;
        msg_init(&msg, AF_INET, 7, RT_SCOPE_UNIVERSE);
        msg_add_attr(&msg, IFA_ADDRESS, &peer, sizeof(peer));
        msg_add_attr(&msg, IFA_LOCAL, &local, sizeof(local));

        run_foreach_case(IFF_UP | IFF_RUNNING | IFF_POINTOPOINT,
                         AF_INET,
                         &msg,
                         1,
                         "192.0.2.1");
}

static void test_ptp_ipv4_local_before_addr(void const *test_data)
{
        (void) test_data;

        struct in_addr peer, local;
        assert(inet_pton(AF_INET, "192.0.2.254", &peer) == 1);
        assert(inet_pton(AF_INET, "192.0.2.1", &local) == 1);

        struct test_ifaddr_msg msg;
        msg_init(&msg, AF_INET, 7, RT_SCOPE_UNIVERSE);
        msg_add_attr(&msg, IFA_LOCAL, &local, sizeof(local));
        msg_add_attr(&msg, IFA_ADDRESS, &peer, sizeof(peer));

        run_foreach_case(IFF_UP | IFF_RUNNING | IFF_POINTOPOINT,
                         AF_INET,
                         &msg,
                         1,
                         "192.0.2.1");
}

static void test_ptp_ipv4_local_only(void const *test_data)
{
        (void) test_data;

        struct in_addr local;
        assert(inet_pton(AF_INET, "198.51.100.1", &local) == 1);

        struct test_ifaddr_msg msg;
        msg_init(&msg, AF_INET, 7, RT_SCOPE_UNIVERSE);
        msg_add_attr(&msg, IFA_LOCAL, &local, sizeof(local));

        run_foreach_case(IFF_UP | IFF_RUNNING | IFF_POINTOPOINT | IFF_NOARP,
                         AF_INET,
                         &msg,
                         1,
                         "198.51.100.1");
}

static void test_ptp_ipv4_addr_only_fallback(void const *test_data)
{
        (void) test_data;

        struct in_addr addr;
        assert(inet_pton(AF_INET, "198.51.100.2", &addr) == 1);

        struct test_ifaddr_msg msg;
        msg_init(&msg, AF_INET, 7, RT_SCOPE_UNIVERSE);
        msg_add_attr(&msg, IFA_ADDRESS, &addr, sizeof(addr));

        run_foreach_case(IFF_UP | IFF_RUNNING | IFF_POINTOPOINT,
                         AF_INET,
                         &msg,
                         1,
                         "198.51.100.2");
}

static void test_ptp_ipv6_addr_before_local(void const *test_data)
{
        (void) test_data;

        struct in6_addr peer, local;
        assert(inet_pton(AF_INET6, "2001:db8::2", &peer) == 1);
        assert(inet_pton(AF_INET6, "2001:db8::1", &local) == 1);

        struct test_ifaddr_msg msg;
        msg_init(&msg, AF_INET6, 7, RT_SCOPE_UNIVERSE);
        msg_add_attr(&msg, IFA_ADDRESS, &peer, sizeof(peer));
        msg_add_attr(&msg, IFA_LOCAL, &local, sizeof(local));

        run_foreach_case(IFF_UP | IFF_RUNNING | IFF_POINTOPOINT,
                         AF_INET6,
                         &msg,
                         1,
                         "2001:db8::1");
}

static void test_ipv6_addr_only(void const *test_data)
{
        (void) test_data;

        struct in6_addr addr;
        assert(inet_pton(AF_INET6, "2001:db8::10", &addr) == 1);

        struct test_ifaddr_msg msg;
        msg_init(&msg, AF_INET6, 7, RT_SCOPE_UNIVERSE);
        msg_add_attr(&msg, IFA_ADDRESS, &addr, sizeof(addr));

        run_foreach_case(IFF_UP | IFF_RUNNING | IFF_BROADCAST,
                         AF_INET6,
                         &msg,
                         1,
                         "2001:db8::10");
}

static void test_ipv4_broadcast_equal(void const *test_data)
{
        (void) test_data;

        struct in_addr addr;
        assert(inet_pton(AF_INET, "203.0.113.5", &addr) == 1);

        struct test_ifaddr_msg msg;
        msg_init(&msg, AF_INET, 7, RT_SCOPE_UNIVERSE);
        msg_add_attr(&msg, IFA_ADDRESS, &addr, sizeof(addr));
        msg_add_attr(&msg, IFA_LOCAL, &addr, sizeof(addr));

        run_foreach_case(IFF_UP | IFF_RUNNING | IFF_BROADCAST,
                         AF_INET,
                         &msg,
                         1,
                         "203.0.113.5");
}

static void test_non_ptp_ipv4_with_peer(void const *test_data)
{
        (void) test_data;

        struct in_addr peer, local;
        assert(inet_pton(AF_INET, "203.0.113.2", &peer) == 1);
        assert(inet_pton(AF_INET, "203.0.113.1", &local) == 1);

        struct test_ifaddr_msg msg;
        msg_init(&msg, AF_INET, 7, RT_SCOPE_UNIVERSE);
        msg_add_attr(&msg, IFA_ADDRESS, &peer, sizeof(peer));
        msg_add_attr(&msg, IFA_LOCAL, &local, sizeof(local));

        run_foreach_case(IFF_UP | IFF_RUNNING | IFF_BROADCAST,
                         AF_INET,
                         &msg,
                         1,
                         "203.0.113.1");
}

static void test_truncated_and_missing_attrs(void const *test_data)
{
        (void) test_data;

        unsigned char const short_bytes[2] = { 0xc0, 0x00 };
        struct in_addr fallback;
        assert(inet_pton(AF_INET, "198.51.100.3", &fallback) == 1);

        // Truncated IFA_LOCAL must be ignored, falling back to valid IFA_ADDRESS.
        struct test_ifaddr_msg msg;
        msg_init(&msg, AF_INET, 7, RT_SCOPE_UNIVERSE);
        msg_add_attr(&msg, IFA_LOCAL, short_bytes, sizeof(short_bytes));
        msg_add_attr(&msg, IFA_ADDRESS, &fallback, sizeof(fallback));
        run_foreach_case(IFF_UP | IFF_RUNNING | IFF_POINTOPOINT,
                         AF_INET,
                         &msg,
                         1,
                         "198.51.100.3");

        // Truncated only attribute must not invoke handler.
        msg_init(&msg, AF_INET, 7, RT_SCOPE_UNIVERSE);
        msg_add_attr(&msg, IFA_ADDRESS, short_bytes, sizeof(short_bytes));
        run_foreach_case(IFF_UP | IFF_RUNNING | IFF_POINTOPOINT,
                         AF_INET,
                         &msg,
                         0,
                         NULL);

        // Positive control: message with only IFA_LABEL must not invoke handler.
        static char const label[] = "sl0";
        msg_init(&msg, AF_INET, 7, RT_SCOPE_UNIVERSE);
        msg_add_attr(&msg, IFA_LABEL, label, sizeof(label));
        run_foreach_case(IFF_UP | IFF_RUNNING | IFF_POINTOPOINT,
                         AF_INET,
                         &msg,
                         0,
                         NULL);
}

static void format_sockaddr(struct sockaddr const *sa,
                            char *out,
                            size_t size)
{
        void const *src;

        if (sa->sa_family == AF_INET)
                src = &((struct sockaddr_in const *) sa)->sin_addr;
        else
                src = &((struct sockaddr_in6 const *) sa)->sin6_addr;

        assert(inet_ntop(sa->sa_family, src, out, (socklen_t) size) != NULL);
}

static void on_new_address(struct mptcpd_interface const *i,
                           struct sockaddr const *sa,
                           void *user_data)
{
        (void) i;
        struct nm_event_capture *const cap = user_data;
        ++cap->new_calls;
        format_sockaddr(sa, cap->last_new, sizeof(cap->last_new));
}

static void on_delete_address(struct mptcpd_interface const *i,
                              struct sockaddr const *sa,
                              void *user_data)
{
        (void) i;
        struct nm_event_capture *const cap = user_data;
        ++cap->del_calls;
        format_sockaddr(sa, cap->last_del, sizeof(cap->last_del));
}

static void test_handle_ifaddr_ptp_lifecycle(void const *test_data)
{
        (void) test_data;

        struct mptcpd_nm nm = {
                .interfaces = l_queue_new(),
                .ops = l_queue_new(),
        };
        struct nm_event_capture cap = { 0 };
        static struct mptcpd_nm_ops const ops = {
                .new_address = on_new_address,
                .delete_address = on_delete_address,
        };
        assert(mptcpd_nm_register_ops(&nm, &ops, &cap));

        struct ifinfomsg ifi = {
                .ifi_family = AF_UNSPEC,
                .ifi_index = 7,
                .ifi_flags = IFF_UP | IFF_RUNNING | IFF_POINTOPOINT,
        };
        handle_link(RTM_NEWLINK, &ifi, (uint32_t) sizeof(ifi), &nm);

        struct in_addr peer, local;
        assert(inet_pton(AF_INET, "192.0.2.254", &peer) == 1);
        assert(inet_pton(AF_INET, "192.0.2.1", &local) == 1);

        struct test_ifaddr_msg msg;
        msg_init(&msg, AF_INET, 7, RT_SCOPE_UNIVERSE);
        msg_add_attr(&msg, IFA_ADDRESS, &peer, sizeof(peer));
        msg_add_attr(&msg, IFA_LOCAL, &local, sizeof(local));

        handle_ifaddr(RTM_NEWADDR, msg.raw, (uint32_t) msg.len, &nm);
        assert(cap.new_calls == 1);
        assert(strcmp(cap.last_new, "192.0.2.1") == 0);

        handle_ifaddr(RTM_DELADDR, msg.raw, (uint32_t) msg.len, &nm);
        assert(cap.del_calls == 1);
        assert(strcmp(cap.last_del, "192.0.2.1") == 0);

        struct mptcpd_interface const *const iface =
                l_queue_peek_head(nm.interfaces);
        assert(iface != NULL);
        assert(l_queue_isempty(iface->addrs));

        l_queue_destroy(nm.ops, l_free);
        l_queue_destroy(nm.interfaces, mptcpd_interface_destroy);
}

int main(void)
{
        test_ptp_ipv4_addr_before_local(NULL);
        test_ptp_ipv4_local_before_addr(NULL);
        test_ptp_ipv4_local_only(NULL);
        test_ptp_ipv4_addr_only_fallback(NULL);
        test_ptp_ipv6_addr_before_local(NULL);
        test_ipv6_addr_only(NULL);
        test_ipv4_broadcast_equal(NULL);
        test_non_ptp_ipv4_with_peer(NULL);
        test_truncated_and_missing_attrs(NULL);
        test_handle_ifaddr_ptp_lifecycle(NULL);

        return 0;
}


/*
  Local Variables:
  c-file-style: "linux"
  End:
*/
