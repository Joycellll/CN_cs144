#include "byte_stream.hh"
#include <algorithm>
#include <iostream> 
// Dummy implementation of a flow-controlled in-memory byte stream.

// For Lab 0, please replace with a real implementation that passes the
// automated checks run by `make check_lab0`.

// You will need to add private members to the class declaration in `byte_stream.hh`

template <typename... Targs>
void DUMMY_CODE(Targs &&... /* unused */) {}

using namespace std;

ByteStream::ByteStream(const size_t capacity_param) // 重命名参数以避免混淆
    : capacity_(capacity_param),        // 初始化成员 capacity
      data_(),                          // 显式调用 std::string 的默认构造函数，确保为空
      input_ended_(false),
      bytes_written_count_(0),
      bytes_read_count_(0),
      _error(false)                    // 显式初始化 _error
{}

size_t ByteStream::write(const string &data) {
    if (input_ended_) { return 0; }
    size_t space_available = this->capacity_ - this->data_.length();
    size_t bytes_can_write = std::min(data.length(), space_available);
    this->data_ += data.substr(0,bytes_can_write);
    bytes_written_count_ += bytes_can_write;
    return bytes_can_write;
}

//! \param[in] len bytes will be copied from the output side of the buffer
string ByteStream::peek_output(const size_t len) const {
    return this->data_.substr(0,len);
}

//! \param[in] len bytes will be removed from the output side of the buffer
void ByteStream::pop_output(const size_t len) {
    size_t actual_len = std::min(len, this->data_.length());
    this->data_.erase(0, actual_len);
    bytes_read_count_ +=  actual_len;
}

//! Read (i.e., copy and then pop) the next "len" bytes of the stream
//! \param[in] len bytes will be popped and returned
//! \returns a string
std::string ByteStream::read(const size_t len) {
    std::string s = peek_output(len);
    pop_output(s.length()); // pop_output 会负责更新 bytes_read_count_
    return s;
}

void ByteStream::end_input() {
    input_ended_ = true;
}

bool ByteStream::input_ended() const { return input_ended_; }

size_t ByteStream::buffer_size() const { 
    size_t buffer_size = data_.length();
    return buffer_size; 
}

bool ByteStream::buffer_empty() const { 
    size_t buffer_size= data_.length();
    if( buffer_size == 0){return true;}
    else{ return false; }
}

bool ByteStream::eof() const { 
    if(input_ended_&& buffer_empty()){return true;}
    return false; }

size_t ByteStream::bytes_written() const {  
    return bytes_written_count_; 
}

size_t ByteStream::bytes_read() const { return bytes_read_count_; }

size_t ByteStream::remaining_capacity() const { 
    size_t buffer_size = this->capacity_ - data_.length();
    return buffer_size; 
 }
