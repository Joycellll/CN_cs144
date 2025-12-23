#include "router.hh"

#include <iostream>

using namespace std;

// Dummy implementation of an IP router

// Given an incoming Internet datagram, the router decides
// (1) which interface to send it out on, and
// (2) what next hop address to send it to.

// For Lab 6, please replace with a real implementation that passes the
// automated checks run by `make check_lab6`.

// You will need to add private members to the class declaration in `router.hh`

template <typename... Targs>
void DUMMY_CODE(Targs &&... /* unused */) {}

//! \param[in] route_prefix The "up-to-32-bit" IPv4 address prefix to match the datagram's destination address against
//! \param[in] prefix_length For this route to be applicable, how many high-order (most-significant) bits of the route_prefix will need to match the corresponding bits of the datagram's destination address?
//! \param[in] next_hop The IP address of the next hop. Will be empty if the network is directly attached to the router (in which case, the next hop address should be the datagram's final destination).
//! \param[in] interface_num The index of the interface to send the datagram out on.
void Router::add_route(const uint32_t route_prefix,
                       const uint8_t prefix_length,
                       const optional<Address> next_hop,
                       const size_t interface_num) {
    cerr << "DEBUG: adding route " << Address::from_ipv4_numeric(route_prefix).ip() << "/" << int(prefix_length)
         << " => " << (next_hop.has_value() ? next_hop->ip() : "(direct)") << " on interface " << interface_num << "\n";
    
    _routing_table.push_back({route_prefix, prefix_length, next_hop, interface_num});
    //DUMMY_CODE(route_prefix, prefix_length, next_hop, interface_num);
    // Your code here.
}

//! \param[in] dgram The datagram to be routed
void Router::route_one_datagram(InternetDatagram &dgram) {
    //DUMMY_CODE(dgram);
    if(dgram.header().ttl<=1){
        return;
    }
    dgram.header().ttl--;
    dgram.header().cksum = 0; // 必须在序列化之前将校验和字段清零
    const string header_bytes_for_checksum = dgram.header().serialize();
    InternetChecksum check;
    check.add(header_bytes_for_checksum); 
    dgram.header().cksum = check.value(); // check.value() 返回的是最终的校验和

    // Your code here.
RouteEntry * best_match_entry = nullptr ;
auto Next_IP = dgram.header().dst;
uint8_t best_prefix_length = 0; // 保持初始化为 0
uint32_t mask = 0;

for(auto &entry: _routing_table){
    mask = (entry.prefix_length == 0) ? 0 : (~0U) << (32 - entry.prefix_length);
    
    // 检查是否匹配
    if ((Next_IP & mask) == (entry.route_prefix & mask)) {
        // 如果 best_match_entry 还没有被设置过 (即第一次找到匹配)，
        // 或者当前条目的前缀长度比当前最佳匹配更长，则更新。
        if (best_match_entry == nullptr || entry.prefix_length > best_prefix_length) {
            best_match_entry = &entry;
            best_prefix_length = entry.prefix_length;
        }
        // 这种逻辑确保了：
        // 1. 如果路由表中只包含 0.0.0.0/0 且它匹配，它会被选中 (因为 best_match_entry == nullptr 为真)。
        // 2. 任何更具体 (prefix_length 更大) 的路由都会优先于 0.0.0.0/0 被选中。
        // 3. 如果有多个相同长度的前缀匹配，路由表中靠前的那个会被选中。
     }
    }

          if (best_match_entry != nullptr) { // 只有找到了匹配的路由条目才进行转发
        // 声明一个 Address 对象来存储下一跳地址
        // 必须初始化，因为 Address 类可能没有默认构造函数
        // Address::from_ipv4_numeric(0) 是一个合法的默认构造方式 (0.0.0.0)
        Address next_hop_address = Address::from_ipv4_numeric(0);

        // 根据路由条目的 next_hop 字段确定实际的下一跳地址
        if (best_match_entry->next_hop.has_value()) {
            // 如果路由条目指定了下一跳 IP，则使用它
            next_hop_address = best_match_entry->next_hop.value();
        } else {
            // 如果路由条目未指定下一跳（直接连接），则使用数据报的目标 IP 作为下一跳
            next_hop_address = Address::from_ipv4_numeric(dgram.header().dst);
        }
        // 通过匹配到的接口发送数据报到确定的下一跳地址
        _interfaces.at(best_match_entry->interface_num).send_datagram(dgram, next_hop_address);
    }

    

}

void Router::route() {
    // Go through all the interfaces, and route every incoming datagram to its proper outgoing interface.
    for (auto &interface : _interfaces) {
        auto &queue = interface.datagrams_out();
        while (not queue.empty()) {
            route_one_datagram(queue.front());
            queue.pop();
        }
    }
}
