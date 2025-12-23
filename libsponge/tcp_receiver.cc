#include "tcp_receiver.hh"
#include <iostream>
// Dummy implementation of a TCP receiver

// For Lab 2, please replace with a real implementation that passes the
// automated checks run by `make check_lab2`.

template <typename... Targs>
void DUMMY_CODE(Targs &&... /* unused */) {}

using namespace std;

void TCPReceiver::segment_received(const TCPSegment &seg) {
if (!_isn_set ){
  if (seg.header().syn == true){
    _isn = seg.header().seqno; // 保存初始序列号
    _isn_set = true;
    } else{
      return;
    }
}
if(seg.header().fin){
        _fin_received = true;
}
// 2. 获取当前的检查点（已提交的字节数）
uint64_t checkpoint = _reassembler.stream_out().bytes_written();

// 3. 计算段的起始绝对序列号
uint64_t abs_seqno_for_segment_start = unwrap(seg.header().seqno,_isn, checkpoint);

// 4. 计算数据在流中的起始绝对序列号
uint64_t abs_seqno_for_data_start;
        if (seg.header().syn) {
// 如果段有 SYN，且它是我们第一次遇到的 SYN (abs_seqno_for_segment_start == 0)
// 那么数据（如果存在）将从绝对序列号 1 开始。
// （SYN本身消耗绝对序列号0）
            abs_seqno_for_data_start = abs_seqno_for_segment_start + 1;
        } else {
// 如果段没有 SYN，那么数据从段的起始绝对序列号开始。
abs_seqno_for_data_start = abs_seqno_for_segment_start;
         }
// 5. 计算向 Reassembler push 的 stream_index
// stream_index = absolute_seqno_for_data_start - 1
// 除非 abs_seqno_for_data_start 是 0（这是不可能的，因为数据至少从 1 开始）
// 正常情况下，第一个数据字节是 abs_seqno 1，对应 stream_index 0。
// 所以，stream_index = abs_seqno_for_data_start - 1; 总是成立。
uint64_t stream_index = abs_seqno_for_data_start - 1;

// 6. 将数据（和可能的EOF标记）推入流重组器
    _reassembler.push_substring(seg.payload().copy(), stream_index, seg.header().fin);
}

optional<WrappingInt32> TCPReceiver::ackno() const {
// 检查是否已收到SYN包(ISN是否已设置)
    if(!_isn_set ){
            return nullopt; // 连接未建立，返回空
    }else{
// 计算第一个尚未接收的字节的绝对序列号
// bytes Written() 返回已正确写入字节流的字节数，即下一个期望的字节索引
            uint64_t first_byte_not_received=_reassembler.stream_out().bytes_written() + 1;
// 如果流输入已结束(即收到了FIN包)，则需要为FIN标志额外增加一个序列号
// 因为FIN标志本身也占用一个序列号
            if(_reassembler.stream_out().input_ended()){
           //   std::cerr << "--- ackno() called fin---"<< std::endl;
            first_byte_not_received += 1;}
// 将绝对序列号转换为32位包装序列号并返回
    // std::cerr << "--- ackno() called ---"<<first_byte_not_received <<_reassembler.stream_out().input_ended() << std::endl;
            return wrap(first_byte_not_received,_isn);
    }
}

// 返回当前接收窗口的大小
// 窗口大小是指第一个未组装的字节索引与第一个不可接受的字节索引之间的距离
// 用于流量控制，限制发送方发送的数据量
size_t TCPReceiver::window_size() const {
// 计算窗口大小：总容量减去字节流中已存储但尚未被应用程序读取的字节数(缓冲区大小)
        return (_capacity - _reassembler.stream_out().buffer_size());
}
