#include "tcp_sender.hh"

#include "tcp_config.hh"
#include <iostream>
#include <random>

// Dummy implementation of a TCP sender

// For Lab 3, please replace with a real implementation that passes the
// automated checks run by `make check_lab3`.

template <typename... Targs>
void DUMMY_CODE(Targs &&... /* unused */) {}

using namespace std;

//! \param[in] capacity the capacity of the outgoing byte stream
//! \param[in] retx_timeout the initial amount of time to wait before retransmitting the oldest outstanding segment
//! \param[in] fixed_isn the Initial Sequence Number to use, if set (otherwise uses a random ISN)
TCPSender::TCPSender(const size_t capacity, const uint16_t retx_timeout, const std::optional<WrappingInt32> fixed_isn)
    : _isn(fixed_isn.value_or(WrappingInt32{random_device()()}))
    , _initial_retransmission_timeout{retx_timeout}
    , _stream(capacity)
    ,_segments_in_flight() {}

uint64_t TCPSender::bytes_in_flight() const { 
    size_t total_bytes = 0;
    for (const auto& segment_pair : _segments_in_flight) {
        total_bytes += segment_pair.first.length_in_sequence_space();
    }
    return total_bytes;
 }

void TCPSender::fill_window() {
    
    uint64_t current_window_size = (_window_size == 0) ? 1 : _window_size;
    uint64_t bytes_in_flight = _next_seqno - _ackno; // 命名更清晰
    // 窗口中实际可用的字节数
    uint64_t window_available_for_new_data = (bytes_in_flight < current_window_size) ? (current_window_size - bytes_in_flight) : 0;


    // 如果还没有发送 SYN
    if (_next_seqno == 0) {
        if (window_available_for_new_data > 0) { // 必须有空间才能发送 SYN
            TCPSegment syn_seg;
            syn_seg.header().syn = true;
            syn_seg.header().seqno = wrap(_next_seqno, _isn); // SYN 的序列号是 ISN

            // 处理 SYN 消耗的序列号和窗口
          
            _segments_out.push(syn_seg);
            _segments_in_flight.push_back({syn_seg, _next_seqno}); // 记录
            _next_seqno += 1; // SYN 占用一个序列号
            bytes_in_flight += 1;
            window_available_for_new_data -= 1; // SYN 消耗一个窗口单位
            
            // 启动定时器
            if (!_timer_running) {
                _timer_running = true;
                _retransmission_timer_ms = 0;
                _current_retransmission_timeout = _initial_retransmission_timeout;
            }
        } else {
            // 如果连 SYN 的空间都没有，就什么都不做
            return; 
        }
    }
   

    // 循环条件：有可用窗口 OR (流结束且FIN未发送，且窗口至少能发FIN)
    // 确保即使没有数据，但能发FIN，也进入循环
    while (window_available_for_new_data > 0 || (_stream.eof() && (!_fin_sent) && (current_window_size > bytes_in_flight))) {
        TCPSegment seg;
        uint64_t segment_seq_len = 0; // 当前段的序列号长度

        // 尝试发送数据
        uint64_t payload_capacity = std::min(
            window_available_for_new_data,
            static_cast<uint64_t>(TCPConfig::MAX_PAYLOAD_SIZE)
        );
        seg.payload() = _stream.read(payload_capacity);
        segment_seq_len += seg.payload().size();

        // 尝试发送 FIN
        // 条件：流已结束 AND FIN尚未发送 AND 窗口中还有FIN所需的空间
        // 注意：window_available_for_new_data 已经减去了 payload 的大小。
        // 所以我们现在需要检查是否有额外的1个字节用于 FIN。
      

        bool can_send_fin = _stream.eof() && !_fin_sent && (window_available_for_new_data - seg.payload().size() >= 1);
         

        if (can_send_fin) {
            seg.header().fin = true;
            _fin_sent = true;
            segment_seq_len += 1; // FIN 占用一个序列号
           
        }

        // 如果当前段既没有 payload，也没有 FIN，且不是 SYN (SYN 已在前面处理)
        // 那么就停止，因为没有东西可发了。
        if (segment_seq_len == 0) {
            break; 
        }
      
        // 填充头部信息
        seg.header().seqno = wrap(_next_seqno, _isn);

        _segments_out.push(seg);
      
       
        _segments_in_flight.push_back({seg, _next_seqno}); 

        _next_seqno += segment_seq_len; 
        bytes_in_flight += segment_seq_len;
        window_available_for_new_data -= segment_seq_len; 

        // 启动定时器
        if (!_timer_running) {
            _timer_running = true;
            _retransmission_timer_ms = 0;
            _current_retransmission_timeout = _initial_retransmission_timeout;
        }

        // 如果发送了 FIN，并且没有更多数据可发送（或者我们决定发送 FIN后停止）
        // 可以考虑 break。但在 active_close 的情况下，FIN 可能是最后一个需要发送的。
        if (seg.header().fin && _stream.buffer_empty()) { // 如果发送了 FIN 且流缓冲区也空了，通常就可以停了
             break; 
        }
    }
 
}

//! \param ackno The remote receiver's ackno (acknowledgment number)
//! \param window_size The remote receiver's advertised window size
void TCPSender::ack_received(const WrappingInt32 ackno, const uint16_t window_size) {
  
    uint64_t absolute_ackno = unwrap(ackno, _isn, _next_seqno);
    if (absolute_ackno > _next_seqno) {
        return;    }
    if (absolute_ackno <= _ackno) {
        _window_size = window_size;
        return;   }
    _window_size = window_size;
    _ackno = absolute_ackno; 
    while (!_segments_in_flight.empty()) {
        const TCPSegment &oldest_segment = _segments_in_flight.front().first;
        uint64_t segment_end_absolute = unwrap(oldest_segment.header().seqno, _isn, _next_seqno) + oldest_segment.length_in_sequence_space();
        if (segment_end_absolute <= _ackno) {
            _segments_in_flight.pop_front();
        } else {
            break;
        }
    }
    _current_retransmission_timeout = _initial_retransmission_timeout; // 重置RTO
    _consecutive_retransmissions_count = 0; // 重置连续重传计数
    _retransmission_timer_ms = 0;   
//    fill_window();
}

//! \param[in] ms_since_last_tick the number of milliseconds since the last call to this method
void TCPSender::tick(const size_t ms_since_last_tick) { 
    if(!_timer_running){
        return;
    }
    _retransmission_timer_ms += ms_since_last_tick;
    if(_retransmission_timer_ms >= _current_retransmission_timeout){
        if(!_segments_in_flight.empty()){
           
            _segments_out.push(_segments_in_flight.front().first);
            _retransmission_timer_ms = 0;
            
            if(_window_size >0|| _segments_in_flight.front().first.header().syn){
                _current_retransmission_timeout*= 2;
                _consecutive_retransmissions_count++;
            }
        }else{
            _timer_running = false;

        }
    }
}

unsigned int TCPSender::consecutive_retransmissions() const { 
    return _consecutive_retransmissions_count; }

void TCPSender::send_empty_segment() {
    TCPSegment seg;
    seg.header().seqno = wrap(_next_seqno, _isn);
    _segments_out.push(seg);
}
