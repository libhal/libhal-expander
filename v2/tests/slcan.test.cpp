// Copyright 2026 Khalil Estell and the libhal contributors
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//      http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.

#include <boost/ut.hpp>

import std;

import hal;
import hal.expander;

namespace {
using hal::expander::slcan::decode;
using hal::expander::slcan::encode;

/// A frame's characters as the text they spell
std::string text_of(hal::can_message const& p_message)
{
  auto const frame = encode(p_message);
  return { frame.span().begin(), frame.span().end() };
}

/// A string as the bytes the decoder takes
std::vector<hal::byte> line(std::string_view p_text)
{
  return { p_text.begin(), p_text.end() };
}

std::optional<hal::can_message> decoded(std::string_view p_text)
{
  auto const bytes = line(p_text);
  return decode(bytes);
}

void encode_test()
{
  using namespace boost::ut;

  "encode() writes a standard data frame"_test = []() {
    // Setup
    hal::can_message const message{ .id = 0x111,
                                    .length = 3,
                                    .payload = { 0xAA, 0xBB, 0xCC } };

    // Exercise and verify
    expect(that % std::string("t1113AABBCC\r") == text_of(message));
  };

  "encode() writes an extended data frame"_test = []() {
    // Setup
    hal::can_message const message{
      .id = 0x123, .extended = true, .length = 1, .payload = { 0xFF }
    };

    // Exercise and verify
    expect(that % std::string("T000001231FF\r") == text_of(message));
  };

  "encode() writes remote frames with a length and no data"_test = []() {
    // Setup
    hal::can_message const standard{ .id = 0x111,
                                     .remote_request = true,
                                     .length = 2,
                                     .payload = { 0x12, 0x34 } };
    hal::can_message const extended{
      .id = 0x123, .extended = true, .remote_request = true, .length = 3
    };

    // Exercise and verify
    expect(that % std::string("r1112\r") == text_of(standard));
    expect(that % std::string("R000001233\r") == text_of(extended));
  };

  "encode() writes upper case digits, and no data for length 0"_test = []() {
    // Setup
    hal::can_message const message{ .id = 0x7AB,
                                    .length = 0,
                                    .payload = { 0xEE } };

    // Exercise and verify
    expect(that % std::string("t7AB0\r") == text_of(message));
    expect(that % std::string("t0000\r") == text_of({}));
  };

  "encode() writes the longest frame in 28 characters"_test = []() {
    // Setup
    hal::can_message const message{
      .id = 0x1ABC'DEF0,
      .extended = true,
      .length = 8,
      .payload = { 0x01, 0x23, 0x45, 0x67, 0x89, 0xAB, 0xCD, 0xEF }
    };

    // Exercise
    auto const frame = encode(message);

    // Verify
    expect(that % std::string("T1ABCDEF080123456789ABCDEF\r") ==
           text_of(message));
    expect(that % hal::expander::slcan::max_frame_size ==
           std::size_t{ frame.size + 1U });
  };

  "encode() cuts the ID to its kind's bits and the length to 8"_test = []() {
    // Setup
    hal::can_message const standard{ .id = 0xFFFF'F123 };
    hal::can_message const extended{ .id = 0xFFFF'FFFF, .extended = true };
    hal::can_message const long_message{
      .id = 1, .length = 200, .payload = { 1, 2, 3, 4, 5, 6, 7, 8 }
    };

    // Exercise and verify
    expect(that % std::string("t1230\r") == text_of(standard));
    expect(that % std::string("T1FFFFFFF0\r") == text_of(extended));
    expect(that % std::string("t001801020304050607"
                              "08\r") ==
           text_of(long_message));
  };
}

void decode_test()
{
  using namespace boost::ut;

  "decode() reads a standard data frame"_test = []() {
    // Exercise
    auto const message = decoded("t1113AABBCC");

    // Verify
    expect(that % true == message.has_value());
    expect(that % 0x111U == message->id);
    expect(that % false == message->extended);
    expect(that % false == message->remote_request);
    expect(that % 3U == message->length);
    expect(that % true ==
           (message->payload == std::array<hal::byte, 8>{ 0xAA, 0xBB, 0xCC }));
  };

  "decode() reads an extended data frame"_test = []() {
    // Exercise
    auto const message = decoded("T1ABCDEF020123");

    // Verify
    expect(that % true == message.has_value());
    expect(that % 0x1ABC'DEF0U == message->id);
    expect(that % true == message->extended);
    expect(that % 2U == message->length);
    expect(that % 0x01U == message->payload[0]);
    expect(that % 0x23U == message->payload[1]);
  };

  "decode() reads a remote frame with a length and no data"_test = []() {
    // Exercise
    auto const standard = decoded("r1112");
    auto const extended = decoded("R000001233");

    // Verify: libhal 4 only accepted these with a length of 0
    expect(that % true == standard.has_value());
    expect(that % true == standard->remote_request);
    expect(that % 2U == standard->length);
    expect(that % true == extended.has_value());
    expect(that % true == (extended->remote_request and extended->extended));
    expect(that % 3U == extended->length);
    expect(that % 0x123U == extended->id);
  };

  "decode() accepts lower case digits"_test = []() {
    // Exercise
    auto const message = decoded("t7ab2cdef");

    // Verify
    expect(that % true == message.has_value());
    expect(that % 0x7ABU == message->id);
    expect(that % 0xCDU == message->payload[0]);
    expect(that % 0xEFU == message->payload[1]);
  };

  "decode() reads what encode() wrote, for every length"_test = []() {
    for (bool const extended : { false, true }) {
      for (bool const remote : { false, true }) {
        for (hal::u8 length = 0; length <= 8; length++) {
          // Setup
          hal::can_message message{ .id = 0x155,
                                    .extended = extended,
                                    .remote_request = remote,
                                    .length = length,
                                    .payload = { 1, 2, 3, 4, 5, 6, 7, 8 } };
          if (remote) {
            message.payload = {};
          }
          auto const frame = encode(message);
          // The characters without their carriage return
          auto const characters = frame.span().first(frame.size - 1U);

          // Exercise
          auto const read = decode(characters);

          // Verify
          expect(that % true == read.has_value());
          expect(that % true == (read == message)) << "length" << length;
        }
      }
    }
  };

  "decode() ignores lines that aren't frames"_test = []() {
    // Exercise and verify
    for (std::string_view const text :
         { "", "\a", "z", "F00", "V1013", "t", "t11", "t111", "T0000012" }) {
      expect(that % false == decoded(text).has_value()) << text;
    }
  };

  "decode() rejects a bad ID, length or data"_test = []() {
    // Exercise and verify
    for (std::string_view const text : {
           "t1G13AABBCC",            // not a hex digit in the ID
           "t1113AABBCG",            // not a hex digit in the data
           "t111GAABBCC",            // not a hex digit in the length
           "t1119AABBCCDDEEFF00AA",  // length above 8
           "t111aAABBCC",            // length above 8, in lower case
           "t1113AABB",              // data too short
           "t1113AABBCCDD",          // data too long
           "t1113AABBC",             // an odd number of data digits
           "r11120",                 // a remote frame has no data
           "tFFF0",                  // 12-bit ID
           "T200000000",             // 30-bit ID
         }) {
      expect(that % false == decoded(text).has_value()) << text;
    }
  };
}
}  // namespace

int main()
{
  encode_test();
  decode_test();
}
