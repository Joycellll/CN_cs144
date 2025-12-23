#include "network_interface.hh"

#include "arp_message.hh"
#include "ethernet_frame.hh"

#include <iostream>

// Dummy implementation of a network interface
// Translates from {IP datagram, next hop address} to link-layer frame, and from link-layer frame to IP datagram

// For Lab 5, please replace with a real implementation that passes the
// automated checks run by `make check_lab5`.

// You will need to add private members to the class declaration in `network_interface.hh`

template <typename... Targs>
void DUMMY_CODE(Targs &&... /* unused */) {}

using namespace std;

//! \param[in] ethernet_address Ethernet (what ARP calls "hardware") address of the interface
//! \param[in] ip_address IP (what ARP calls "protocol") address of the interface
NetworkInterface::NetworkInterface(const EthernetAddress &ethernet_address, const Address &ip_address)
    : _ethernet_address(ethernet_address), _ip_address(ip_address), ARP_Map(),   _pending_datagrams(),    _arp_request_timers()   {
    cerr << "DEBUG: Network interface has Ethernet address " << to_string(_ethernet_address) << " and IP address "
         << ip_address.ip() << "\n";
}

//! \param[in] dgram the IPv4 datagram to be sent
//! \param[in] next_hop the IP address of the interface to send it to (typically a router or default gateway, but may also be another host if directly connected to the same network as the destination)
//! (Note: the Address type can be converted to a uint32_t (raw 32-bit IP address) with the Address::ipv4_numeric() method.)
void NetworkInterface::send_datagram(const InternetDatagram &dgram, const Address &next_hop) {
    // convert IP address of next hop to raw 32-bit representation (used in ARP header)
    const uint32_t next_hop_ip = next_hop.ipv4_numeric();
    auto next_hop_mac = ARP_Map.find(next_hop_ip);
    if( next_hop_mac!= ARP_Map.end()){
        EthernetFrame next_frame_send;
        next_frame_send.header().type = EthernetHeader::TYPE_IPv4;
        next_frame_send.header().dst = next_hop_mac->second.first;
        next_frame_send.header().src = _ethernet_address;
        next_frame_send.payload() = dgram.serialize();
        //立即发送
        _frames_out.push(next_frame_send);
    }else{

        _pending_datagrams[next_hop_ip].push(dgram);
        auto arp_request_timer_it = _arp_request_timers.find(next_hop_ip);
        if(arp_request_timer_it == _arp_request_timers.end()){

        EthernetFrame next_frame_send_arp;
        next_frame_send_arp.header().type = EthernetHeader::TYPE_ARP;
        next_frame_send_arp.header().dst = ETHERNET_BROADCAST;
        next_frame_send_arp.header().src = _ethernet_address;

        ARPMessage arp_request;
        arp_request.opcode = ARPMessage::OPCODE_REQUEST;
        arp_request.sender_ethernet_address = _ethernet_address;
        arp_request.sender_ip_address = _ip_address.ipv4_numeric();
        arp_request.target_ethernet_address = {0, 0, 0, 0, 0, 0} ;
        arp_request.target_ip_address = next_hop_ip;

        next_frame_send_arp.payload() = arp_request.serialize();
        //立即发送


        _frames_out.push(next_frame_send_arp);
        _arp_request_timers[next_hop_ip] = 0;
        }
    }
   // DUMMY_CODE(dgram, next_hop, next_hop_ip);


}

//! \param[in] frame the incoming Ethernet frame
optional<InternetDatagram> NetworkInterface::recv_frame(const EthernetFrame &frame) {
   // DUMMY_CODE(frame);
    //return {};
    if(frame.header().dst != _ethernet_address&& frame.header().dst != ETHERNET_BROADCAST){
        return{};
    }
    if(frame.header().type == EthernetHeader::TYPE_IPv4){

        InternetDatagram dgram;
        if(dgram.parse(frame.payload()) == ParseResult::NoError){
            return dgram;
        }
    }else if(frame.header().type == EthernetHeader::TYPE_ARP){
        ARPMessage arpmessage;
        ParseResult result = arpmessage.parse(frame.payload());
        if(result == ParseResult::NoError &&arpmessage.supported()){
            ARP_Map[arpmessage.sender_ip_address] = {arpmessage.sender_ethernet_address,30000};
         if(arpmessage.opcode == ARPMessage::OPCODE_REQUEST){
            if(arpmessage.target_ip_address == _ip_address.ipv4_numeric()){
                EthernetFrame arp_frame;
                arp_frame.header().src = _ethernet_address;                  // 源 MAC 是本接口的 MAC
                arp_frame.header().dst = arpmessage.sender_ethernet_address;    // 目标 MAC 是请求者的 MAC
                arp_frame.header().type = EthernetHeader::TYPE_ARP;          // 类型为 ARP

                ARPMessage arpreply;
                arpreply.opcode = ARPMessage::OPCODE_REPLY;
                arpreply.sender_ethernet_address = _ethernet_address;
                arpreply.sender_ip_address = _ip_address.ipv4_numeric();
                arpreply.target_ethernet_address = arpmessage.sender_ethernet_address;
                arpreply.target_ip_address = arpmessage.sender_ip_address;

                arp_frame.payload() = arpreply.serialize();
                _frames_out.push(arp_frame);
            }
         }else if(arpmessage.opcode == ARPMessage::OPCODE_REPLY){
            auto pending_datagrams_iter = _pending_datagrams.find(arpmessage.sender_ip_address);
            if( pending_datagrams_iter !=  _pending_datagrams.end()){
                while (!pending_datagrams_iter->second.empty()){
                    InternetDatagram dgram_to_send = pending_datagrams_iter->second.front();
                    pending_datagrams_iter->second.pop();

                    EthernetFrame frame_to_send;
                    frame_to_send.header().src = _ethernet_address;
                    frame_to_send.header().dst = arpmessage.sender_ethernet_address; // 使用 ARP 回复中学习到的 MAC 地址
                    frame_to_send.header().type = EthernetHeader::TYPE_IPv4;
                    frame_to_send.payload() = dgram_to_send.serialize();
                    _frames_out.push(frame_to_send);
                }

                _pending_datagrams.erase(pending_datagrams_iter);
            }
             _arp_request_timers.erase(arpmessage.sender_ip_address);
         }
        }
        
    }return {};
}

//! \param[in] ms_since_last_tick the number of milliseconds since the last call to this method
void NetworkInterface::tick(const size_t ms_since_last_tick) { 
    auto arp_cache_it = ARP_Map.begin();
    while (arp_cache_it != ARP_Map.end()) {
        if (arp_cache_it->second.second <= ms_since_last_tick) {
            // 已过期，清除
            arp_cache_it = ARP_Map.erase(arp_cache_it);
        } else {
            // 未过期，减少剩余时间
            arp_cache_it->second.second -= ms_since_last_tick;
            ++arp_cache_it;
        }
    }

    // 检查各项 ARP 请求，如果已过期，则清除，下次需要重新请求，其余请求的剩余时间减少 ms_since_last_tick
    auto arp_request_timer_it = _arp_request_timers.begin();
    while (arp_request_timer_it != _arp_request_timers.end()) {
        arp_request_timer_it->second += ms_since_last_tick; // 增加已过去的时间
        if (arp_request_timer_it->second >= 5000) {
            // 已过期，清除，下次需要重新请求
            arp_request_timer_it = _arp_request_timers.erase(arp_request_timer_it);
            // 注意：这里只清除了计时器。待发送的数据报仍然保留在 _pending_datagrams 中，
            // 下次 send_datagram 再次被调用时，会重新发送 ARP 请求。
        } else {
            ++arp_request_timer_it;
        }
    }
   //DUMMY_CODE(ms_since_last_tick); 
}
