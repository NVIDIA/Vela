// SPDX-FileCopyrightText: Copyright (c) 2026 NVIDIA CORPORATION & AFFILIATES. All rights reserved.
// SPDX-License-Identifier: Apache-2.0

#pragma once

// std
#include <charconv>
#include <system_error>
#include <type_traits>
#include <version>
#if !defined(__cpp_lib_to_chars) || __cpp_lib_to_chars < 201611L
#include <cctype>
#include <cerrno>
#include <cstdlib>
#include <string>
#endif

namespace vsr::core {

/*
 * std::from_chars for integers and floating-point numbers alike.
 *
 * Some standard libraries (Apple's libc++ before LLVM 20, for one) ship only
 * the integer overloads. There, floating-point values are parsed with
 * strtof/strtod/strtold, made to follow from_chars: no leading whitespace or
 * '+', no hex prefix, and an out-of-range value leaves `value` untouched. That
 * fallback reads the decimal point of the C locale, so it is only exact while
 * the program does not call setlocale.
 *
 * Example:
 *   float f = 0.f;
 *   auto r = fromChars(s.data(), s.data() + s.size(), f);
 *   bool whole = r.ec == std::errc() && r.ptr == s.data() + s.size();
 */

template <typename T>
std::from_chars_result fromChars(const char *first, const char *last, T &value)
{
  static_assert(std::is_arithmetic_v<T> && !std::is_same_v<T, bool>,
      "fromChars parses integers and floating-point numbers");
#if !defined(__cpp_lib_to_chars) || __cpp_lib_to_chars < 201611L
  if constexpr (std::is_floating_point_v<T>) {
    if (first == last || *first == '+'
        || std::isspace(static_cast<unsigned char>(*first)))
      return {first, std::errc::invalid_argument};

    std::string copy(first, last);
    // from_chars reads "0x1p3" as the "0" alone; strtod would read hex.
    const size_t lead = copy[0] == '-' ? 1 : 0;
    if (copy.size() > lead + 1 && copy[lead] == '0'
        && (copy[lead + 1] == 'x' || copy[lead + 1] == 'X'))
      copy.resize(lead + 1);

    char *end = nullptr;
    errno = 0;
    T parsed{};
    if constexpr (std::is_same_v<T, float>)
      parsed = std::strtof(copy.c_str(), &end);
    else if constexpr (std::is_same_v<T, double>)
      parsed = std::strtod(copy.c_str(), &end);
    else
      parsed = std::strtold(copy.c_str(), &end);

    if (end == copy.c_str())
      return {first, std::errc::invalid_argument};
    const char *ptr = first + (end - copy.c_str());
    if (errno == ERANGE)
      return {ptr, std::errc::result_out_of_range};
    value = parsed;
    return {ptr, std::errc()};
  } else
#endif
    return std::from_chars(first, last, value);
}

} // namespace vsr::core
