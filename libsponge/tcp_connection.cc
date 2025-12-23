#include "tcp_connection.hh"

#include <iostream>

// Dummy implementation of a TCP connection

// For Lab 4, please replace with a real implementation that passes the
// automated checks run by `make check`.

template <typename... Targs>
void DUMMY_CODE(Targs &&... /* unused */) {}

using namespace std;


// 在 TCPConnection::send_segments() 中
void TCPConnection::send_segments() {
  //  std::cerr << "--- TCPConnection::send_segments() called ---"<<_is_active << std::endl;
    if (!_is_active) {
         //std::cerr << "--- TCPConnection::send_segments() finished !_is_active ---" << std::endl;
        return;
    }
    while (!_sender.segments_out().empty()) {
        TCPSegment seg = _sender.segments_out().front();
        _sender.segments_out().pop();
        
        // 只有当接收方有 ACK 序号时，才设置或更新段的 ACK 标志和相关字段
        // 注意：不应该覆盖 TCPSender 可能已经设置的 ACK 标志，除非这是明确的设计
        // 更好的做法是，TCPSender 在生成段时就应该决定是否设置 ACK 标志
        // 但如果你的设计是 TCPConnection 统一处理 ACK 字段，那么应该如下：
        if (_receiver.ackno().has_value()) {
            seg.header().ack = true; // 即使 TCPSender 设置了 false，这里也可能覆盖为 true
            seg.header().ackno = _receiver.ackno().value();
        }
        // 窗口大小也类似，通常由 TCPSender 根据接收到的窗口更新
        // 如果你的设计是 TCPConnection 统一设置，那么：
        seg.header().win = static_cast<uint16_t>(_receiver.window_size());
        _segments_out.push(seg);
    }
}


size_t TCPConnection::remaining_outbound_capacity() const { return _sender.stream_in().remaining_capacity();} 

size_t TCPConnection::bytes_in_flight() const { return _sender.bytes_in_flight(); }

size_t TCPConnection::unassembled_bytes() const { return _receiver.unassembled_bytes() ; }

size_t TCPConnection::time_since_last_segment_received() const { return _time_since_last_segment_received_ms; }

void TCPConnection::segment_received(const TCPSegment &seg) {
    // 收到任何报文都意味着连接是活跃的，重置非活跃计时器
    _time_since_last_segment_received_ms = 0;
    // --- 步骤 1: 处理RST标志 (最高优先级) ---
    // 如果收到RST，立即将连接标记为错误并设置为非活跃状态。
    if (seg.header().rst) {
        // 标记双向流都出错
        _receiver.stream_out().set_error();
        _sender.stream_in().set_error();
        _is_active = false; // 连接立即终止
        return;
    }
    // --- 步骤 2: 处理LISTEN状态 ---
    // 这是服务器在建立连接前的特殊状态。
    // 此时只接受SYN报文，忽略所有其他类型的报文。
    // _sender.next_seqno_absolute() == 0 标志着SYN还未发送。
    if (!_receiver.ackno().has_value() && _sender.next_seqno_absolute() == 0) {
        if (!seg.header().syn) {
            // 在LISTEN状态，只对SYN有反应
            return;
        }
    }
    // --- 步骤 3: 将报文交给TCPReceiver处理 ---
    // TCPReceiver会处理SYN/FIN标志，检查序列号，并将数据写入ByteStream。
    // 处理后，它会更新自己的ackno和窗口大小。
    _receiver.segment_received(seg);
    // --- 步骤 4: 如果报文有ACK标志，通知TCPSender ---
    // TCPSender会根据收到的ackno和window size，确认已发送的数据并调整其发送窗口。
    if (seg.header().ack) {
        _sender.ack_received(seg.header().ackno, seg.header().win);
    }
    // --- 步骤 5: 让TCPSender填充窗口 ---
    // 在接收到报文（尤其是ACK）后，发送窗口可能变大，或者流中有了新的数据/FIN。
    // 调用fill_window()可以让TCPSender生成新的报文段（数据、SYN或FIN）。
    _sender.fill_window();
    // --- 步骤 6: 决定是否发送一个空的ACK报文 ---
    // 核心原则：当收到消耗序列号的报文(SYN/FIN/DATA)，而我们又没有任何数据或FIN可以捎带ACK时，
    // 就必须立即回复一个空的ACK报文，以确认收到的数据。
    if (seg.length_in_sequence_space() > 0 && _sender.segments_out().empty()) {
        _sender.send_empty_segment();
    }

    // --- 步骤 7: 发送所有待发送的报文 ---
    // 将TCPSender队列中所有准备好的报文段（包括数据、FIN或刚刚生成的空ACK）
    // 附加最新的ackno和window size信息后，移交到TCPConnection的发送队列。
    send_segments();

    // --- 步骤 8: 检查并更新连接的关闭状态 ---
    // 这个逻辑必须放在最后，因为它可能将 _is_active 置为 false。

    // 判断是否为被动关闭方。如果对方已关闭(FIN_RECV)，而我方还未关闭(eof()为false)，
    // 则我方是被动关闭，无需进入TIME_WAIT状态。
    if (_receiver.stream_out().eof() && !_sender.stream_in().eof()) {
        _linger_after_streams_finish = false;
    }

    // 检查连接是否可以完全终止。
    // 条件：入向流结束(收到FIN)，出向流结束(发送完FIN且所有数据被确认)。
    bool inbound_stream_finished = _receiver.stream_out().eof();
    bool outbound_stream_finished = _sender.stream_in().eof() && (bytes_in_flight() == 0);

    if (inbound_stream_finished && outbound_stream_finished) {
        // 如果不需要linger(通常是被动关闭方)，则立即将连接置为非活跃。
        if (!_linger_after_streams_finish) {
            _is_active = false;
        }
        // 如果需要linger(主动关闭方)，则保持_is_active为true，
        // 等待tick()函数在TIME_WAIT超时后将其置为false。
    }
}

bool TCPConnection::active() const { return _is_active;}

size_t TCPConnection::write(const string &data) {
    size_t bytes_written = _sender.stream_in().write(data);
    _sender.fill_window(); // 写入数据后尝试填充窗口并发送
    send_segments();
    return bytes_written;
}

//! \param[in] ms_since_last_tick number of milliseconds since the last call to this method
void TCPConnection::tick(const size_t ms_since_last_tick) { 
    // 1. 告诉TCPSender时间的流逝
     _sender.tick(ms_since_last_tick);
     
    // 2. 如果连续重传的次数超过上限，则终止连接，并发送一个重置段给对端
    if (_sender.consecutive_retransmissions() > TCPConfig::MAX_RETX_ATTEMPTS) {
        // 发送RST段
        send_rst_segment();
        
        // 设置流错误状态
        _receiver.stream_out().set_error();
        _sender.stream_in().set_error();
        _is_active = false;
        _linger_after_streams_finish = false;
        return;
    }
    
    // 3. 如有必要，结束连接
    // 检查是否可以结束连接
       // 更新 linger 计时器
    // 只有当所有流都结束了，才开始计时
    bool prerequisite = (_receiver.stream_out().eof() && 
                        _sender.stream_in().eof() && 
                        _sender.bytes_in_flight() == 0);
                        
    if (prerequisite) {
        if (!_linger_after_streams_finish) {
            // 不需要 linger，直接结束
             _is_active = false;
        } else {
            // 需要 linger，计时
            _time_since_last_segment_received_ms += ms_since_last_tick;
            if (_time_since_last_segment_received_ms >= 10 * _cfg.rt_timeout) {
                _is_active = false;
            }
        }
    }
    
    // 只要 active 就尝试发送
    send_segments();
}

void TCPConnection::end_input_stream() {
   // std::cerr << "---end_input_stream---\n" << std::endl;
    _sender.stream_in().end_input();
    _sender.fill_window();
    send_segments();
}

void TCPConnection::connect() {
    _sender.fill_window();
    send_segments();
}

TCPConnection::~TCPConnection() {
    try {
        if (active()) {
          //  cerr << "Warning: Unclean shutdown of TCPConnection\n";

            // Your code here: need to send a RST segment to the peer
            send_rst_segment();
        }
    } catch (const exception &e) {
        //std::cerr << "Exception destructing TCP FSM: " << e.what() << std::endl;
    }
}
void TCPConnection::send_rst_segment() {
    // 发送一个设置了RST标志的空段
    _sender.send_empty_segment();
    
    if (!_sender.segments_out().empty()) {
        TCPSegment seg = _sender.segments_out().front();
        _sender.segments_out().pop();
        
        // 设置RST标志
        seg.header().rst = true;
        
        // 如果需要，设置ACK信息
        if (_receiver.ackno().has_value()) {
            seg.header().ack = true;
            seg.header().ackno = _receiver.ackno().value();
            seg.header().win = _receiver.window_size();
        }
        
        _segments_out.push(seg);
    }
}

// 假设你有一个成员变量用于标记是否进入了“流全部结束”状态，
// 并且_time_after_end是这个状态下才开始计时的“逗留时间”
// bool _in_final_state = false; // 在 TCPConnection.h 中声明，并在构造函数中初始化为false

bool TCPConnection::check_connection_should_end(const size_t ms_since_last_tick) {
    // 检查四个条件，判断是否可以结束连接
    // 1. 入站流已经全部接收完毕
    bool inbound_finished = _receiver.stream_out().eof();
    
    // 2. 出站流已经全部发送完毕
    bool outbound_finished = _sender.stream_in().eof() && 
                            _sender.bytes_in_flight() == 0;
    
    // 3. 需要发送的数据对方已完全确认
    bool all_data_acked = _sender.bytes_in_flight() == 0;
    
    // 4. 检查是否需要逗留
    if (inbound_finished && outbound_finished && all_data_acked) {
        _end = true;
        _time_after_end += ms_since_last_tick;
        
        if (_linger_after_streams_finish) {
            // 如果设置了linger，需要等待一段时间
            // 这里应该有一个计时器，但在简单的实现中，我们可以在tick中处理
            // cerr << "_time_after_end"<<_is_active<<_time_after_end<<"\n";
            if(_time_after_end >=10 * _cfg.rt_timeout ){return true;}
            return false;  // 在实际实现中，这里需要检查是否等待了足够的时间
        } else {
            return true;  // 不需要逗留，可以立即结束
        }
    }
    
    return false;
}