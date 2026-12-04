#include "core/fft.h"

#include <cmath>

namespace myvoice
{
void Fft(std::vector<std::complex<float>> &data, bool inverse)
{
    const size_t n = data.size();
    if (n < 2)
    {
        return;
    }
    for (size_t i = 1, j = 0; i < n; ++i)
    {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1)
        {
            j ^= bit;
        }
        j ^= bit;
        if (i < j)
        {
            std::swap(data[i], data[j]);
        }
    }
    for (size_t length = 2; length <= n; length <<= 1)
    {
        const double angle = 2.0 * M_PI / static_cast<double>(length) * (inverse ? 1.0 : -1.0);
        const std::complex<float> step(
            static_cast<float>(std::cos(angle)), static_cast<float>(std::sin(angle))
        );
        for (size_t i = 0; i < n; i += length)
        {
            std::complex<float> w(1.0f, 0.0f);
            for (size_t k = 0; k < length / 2; ++k)
            {
                const std::complex<float> u = data[i + k];
                const std::complex<float> v = data[i + k + length / 2] * w;
                data[i + k] = u + v;
                data[i + k + length / 2] = u - v;
                w *= step;
            }
        }
    }
    if (inverse)
    {
        const float scale = 1.0f / static_cast<float>(n);
        for (auto &x : data)
        {
            x *= scale;
        }
    }
}

size_t NextPowerOfTwo(size_t n)
{
    size_t p = 1;
    while (p < n)
    {
        p <<= 1;
    }
    return p;
}

std::vector<float> HannWindow(size_t length)
{
    std::vector<float> window(length);
    for (size_t i = 0; i < length; ++i)
    {
        window[i] = static_cast<float>(0.5 - 0.5 * std::cos(2.0 * M_PI * i / length));
    }
    return window;
}
} // namespace myvoice
