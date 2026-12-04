#pragma once
#include <complex>
#include <vector>

namespace myvoice
{
// In-place iterative radix-2 Cooley-Tukey FFT. data.size() must be a power of two.
void Fft(std::vector<std::complex<float>> &data, bool inverse);

size_t NextPowerOfTwo(size_t n);

// Periodic Hann window of the given length (suitable for 75% overlap-add with sqrt scaling).
std::vector<float> HannWindow(size_t length);
} // namespace myvoice
