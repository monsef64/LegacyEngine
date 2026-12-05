#pragma once
#include "memory/tracked_allocator.hpp"
#include <deque>
#include <list>
#include <string>
#include <vector>
// Native ownership outside the Lua VM allocator, sharing the Scripts ceiling.
// Retained capacities stay charged; these aliases do not intercept third parties.
template <class T> using ScriptAllocator = LowMemory::TrackedAllocator<T, LowMemory::Tag::Scripts>;
template <class T> using ScriptArray = std::vector<T, ScriptAllocator<T>>;
template <class T> using ScriptDeque = std::deque<T, ScriptAllocator<T>>;
template <class T> using ScriptList = std::list<T, ScriptAllocator<T>>;
using ScriptText = std::basic_string<char, std::char_traits<char>, ScriptAllocator<char>>;
