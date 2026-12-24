// Numbers as text for the screen.
#pragma once
#include <string>

namespace qc {
std::string number(double v, int digits = 3); // 1.23 x 10^4 style for large and small numbers
// A length with a unit that makes the number easy to read, from femtometres to millions of light years.
std::string lengthText(double metres);
// A time with a unit that makes the number easy to read, from attoseconds to billions of years.
std::string timeText(double seconds);
} // namespace qc
