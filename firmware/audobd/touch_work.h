#pragma once
#include <stddef.h>
#include <new>
#include <type_traits>

// Touch loopTask runs phoneTick and touchUiDraw in sequence. The next use
// ends the previous object's lifetime. Never keep a pointer in a callback,
// a worker, a drawing command, or the Bluetooth transmit/retry queue.
namespace touch_work {
constexpr size_t capacity=1536;
inline void *storage(){
  alignas(8) static unsigned char bytes[capacity];
  return bytes;
}
}
template<class T> T &touchWork(){
  static_assert(sizeof(T)<=touch_work::capacity && alignof(T)<=8, "Touch scratch overflow");
  static_assert(std::is_trivial<T>::value, "Only plain temporary data can overlap");
  return *::new(touch_work::storage()) T;
}
template<class T,size_t N> struct TouchArray { T data[N]; };
