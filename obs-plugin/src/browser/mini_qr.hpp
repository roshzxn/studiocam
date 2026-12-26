#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>

namespace studiocam {

// Self-contained QR Code (Byte mode, ECC Level L, Versions 1..5, up to 108 bytes).
// Zero external dependencies; renders crisp QR codes inside StudioCamDock.
struct QrMatrix {
    int size = 0;
    std::vector<uint8_t> modules; // 1 = dark, 0 = light (row-major size * size)

    bool get(int x, int y) const {
        if (x < 0 || y < 0 || x >= size || y >= size) return false;
        return modules[static_cast<size_t>(y * size + x)] != 0;
    }
};

namespace detail {

inline uint8_t gf_mul(uint8_t a, uint8_t b) {
    uint8_t res = 0;
    for (int i = 0; i < 8; ++i) {
        if (b & 1) res ^= a;
        bool hi = (a & 0x80) != 0;
        a = static_cast<uint8_t>(a << 1);
        if (hi) a ^= 0x1D;
        b >>= 1;
    }
    return res;
}

inline std::vector<uint8_t> rs_generator(int degree) {
    std::vector<uint8_t> poly = {1};
    uint8_t root = 1;
    for (int i = 0; i < degree; ++i) {
        std::vector<uint8_t> next(poly.size() + 1, 0);
        for (size_t j = 0; j < poly.size(); ++j) {
            next[j] ^= poly[j];
            next[j + 1] ^= gf_mul(poly[j], root);
        }
        poly = std::move(next);
        root = gf_mul(root, 0x02);
    }
    poly.erase(poly.begin()); // drop leading x^degree term
    return poly;
}

inline std::vector<uint8_t> rs_remainder(const std::vector<uint8_t>& data, int ec_len) {
    auto gen = rs_generator(ec_len);
    std::vector<uint8_t> rem(static_cast<size_t>(ec_len), 0);
    for (uint8_t b : data) {
        uint8_t factor = b ^ rem[0];
        rem.erase(rem.begin());
        rem.push_back(0);
        for (int i = 0; i < ec_len; ++i) {
            rem[static_cast<size_t>(i)] ^= gf_mul(gen[static_cast<size_t>(i)], factor);
        }
    }
    return rem;
}

} // namespace detail

inline QrMatrix encode_qr_l(const std::string& text) {
    struct Spec { int ver; int sz; int data_cw; int ec_cw; int align_pos; };
    static constexpr std::array<Spec, 5> specs = {{
        {1, 21,  19,  7,  0},
        {2, 25,  34, 10, 18},
        {3, 29,  55, 15, 22},
        {4, 33,  80, 20, 26},
        {5, 37, 108, 26, 30},
    }};

    const Spec* spec = nullptr;
    for (const auto& s : specs) {
        if (static_cast<int>(text.size()) + 2 <= s.data_cw) {
            spec = &s;
            break;
        }
    }
    if (!spec) return {};

    // Build bit stream: 0100 (Byte), 8-bit length, payload, terminator, pad bytes
    std::vector<uint8_t> bits;
    auto push_bits = [&](uint32_t val, int n) {
        for (int i = n - 1; i >= 0; --i) bits.push_back(static_cast<uint8_t>((val >> i) & 1U));
    };
    push_bits(0b0100, 4);
    push_bits(static_cast<uint32_t>(text.size()), 8);
    for (unsigned char ch : text) push_bits(ch, 8);

    const int max_bits = spec->data_cw * 8;
    const int term = std::min(4, max_bits - static_cast<int>(bits.size()));
    for (int i = 0; i < term; ++i) bits.push_back(0);
    while (bits.size() % 8 != 0) bits.push_back(0);

    std::vector<uint8_t> data_cw;
    for (size_t i = 0; i < bits.size(); i += 8) {
        uint8_t b = 0;
        for (int j = 0; j < 8; ++j) b = static_cast<uint8_t>((b << 1) | bits[i + j]);
        data_cw.push_back(b);
    }
    for (int i = 0; static_cast<int>(data_cw.size()) < spec->data_cw; ++i) {
        data_cw.push_back((i % 2 == 0) ? 0xEC : 0x11);
    }

    auto ec_cw = detail::rs_remainder(data_cw, spec->ec_cw);
    std::vector<uint8_t> all_bits;
    for (uint8_t cw : data_cw) {
        for (int i = 7; i >= 0; --i) all_bits.push_back(static_cast<uint8_t>((cw >> i) & 1U));
    }
    for (uint8_t cw : ec_cw) {
        for (int i = 7; i >= 0; --i) all_bits.push_back(static_cast<uint8_t>((cw >> i) & 1U));
    }

    const int n = spec->sz;
    const size_t n_sz = static_cast<size_t>(n);
    const size_t mod_count = n_sz * n_sz;
    QrMatrix qr;
    qr.size = n;
    qr.modules.assign(mod_count, 0);
    std::vector<uint8_t> is_func(mod_count, 0);

    auto set_qr = [&](int x, int y, uint8_t val) {
        if (x < 0 || y < 0 || x >= n || y >= n) return;
        const size_t idx = static_cast<size_t>(y) * n_sz + static_cast<size_t>(x);
        if (idx < mod_count) qr.modules[idx] = val;
    };

    auto set_func = [&](int x, int y, bool dark) {
        if (x < 0 || y < 0 || x >= n || y >= n) return;
        const size_t idx = static_cast<size_t>(y) * n_sz + static_cast<size_t>(x);
        if (idx < mod_count) {
            qr.modules[idx] = dark ? 1 : 0;
            is_func[idx] = 1;
        }
    };

    auto draw_finder = [&](int cx, int cy) {
        for (int dy = -4; dy <= 4; ++dy) {
            for (int dx = -4; dx <= 4; ++dx) {
                int dist = std::max(std::abs(dx), std::abs(dy));
                set_func(cx + dx, cy + dy, dist != 2 && dist != 4);
            }
        }
    };
    draw_finder(3, 3);
    draw_finder(n - 4, 3);
    draw_finder(3, n - 4);

    if (spec->align_pos > 0) {
        const int c = spec->align_pos;
        for (int dy = -2; dy <= 2; ++dy) {
            for (int dx = -2; dx <= 2; ++dx) {
                int dist = std::max(std::abs(dx), std::abs(dy));
                set_func(c + dx, c + dy, dist != 1);
            }
        }
    }

    for (int i = 8; i < n - 8; ++i) {
        set_func(6, i, (i % 2) == 0);
        set_func(i, 6, (i % 2) == 0);
    }
    set_func(8, n - 8, true);

    // Reserve format info cells
    for (int i = 0; i <= 8; ++i) {
        if (i != 6) {
            is_func[static_cast<size_t>(8 * n + i)] = 1;
            is_func[static_cast<size_t>(i * n + 8)] = 1;
        }
    }
    for (int i = 0; i < 8; ++i) {
        is_func[static_cast<size_t>(8 * n + (n - 1 - i))] = 1;
        if (i < 7) is_func[static_cast<size_t>((n - 1 - i) * n + 8)] = 1;
    }

    // Place data bits (zigzag right-to-left, flipping direction per 2-col strip)
    size_t bit_idx = 0;
    bool upward = true;
    for (int right = n - 1; right >= 1; right -= 2) {
        if (right == 6) right = 5;
        for (int vert = 0; vert < n; ++vert) {
            int y = upward ? (n - 1 - vert) : vert;
            for (int j = 0; j < 2; ++j) {
                int x = right - j;
                if (!is_func[static_cast<size_t>(y * n + x)] && bit_idx < all_bits.size()) {
                    qr.modules[static_cast<size_t>(y * n + x)] = all_bits[bit_idx++];
                }
            }
        }
        upward = !upward;
    }

    // Apply Mask 0 ((x + y) % 2 == 0) + Format Bits (ECC-L = 01, Mask = 000 -> 0x77C4)
    auto apply_mask_format = [&](int mask) {
        for (int y = 0; y < n; ++y) {
            for (int x = 0; x < n; ++x) {
                if (is_func[static_cast<size_t>(y * n + x)]) continue;
                bool inv = false;
                if (mask == 0) inv = ((x + y) % 2) == 0;
                else if (mask == 1) inv = (y % 2) == 0;
                else if (mask == 2) inv = (x % 3) == 0;
                else if (mask == 3) inv = ((x + y) % 3) == 0;
                if (inv) qr.modules[static_cast<size_t>(y * n + x)] ^= 1;
            }
        }
        // BCH(15,5) format bits for ECC-L (01) + mask (0..3), XOR 0x5412
        uint32_t data = static_cast<uint32_t>((1 << 3) | mask);
        uint32_t rem = data;
        for (int i = 0; i < 10; ++i) rem = (rem << 1) ^ (((rem >> 9) & 1) * 0x537U);
        uint32_t bits_fmt = ((data << 10) | rem) ^ 0x5412U;
        // Top-left format strip: bit 14..9 at (0..5,8), bit 8 at (7,8), bit 7 at (8,8), bit 6 at (8,7), bit 5..0 at (8,5..0)
        for (int i = 0; i <= 5; ++i) set_qr(i, 8, (bits_fmt >> (14 - i)) & 1U);
        set_qr(7, 8, (bits_fmt >> 8) & 1U);
        set_qr(8, 8, (bits_fmt >> 7) & 1U);
        set_qr(8, 7, (bits_fmt >> 6) & 1U);
        for (int i = 0; i <= 5; ++i) set_qr(8, i, (bits_fmt >> i) & 1U);

        // Top-right & bottom-left format strips: bits 7..0 at (n-8..n-1, 8), bits 8..14 at (8, n-7..n-1)
        for (int i = 0; i < 8; ++i) set_qr(n - 1 - i, 8, (bits_fmt >> i) & 1U);
        for (int i = 8; i < 15; ++i) set_qr(8, n - 15 + i, (bits_fmt >> i) & 1U);
    };

    apply_mask_format(0);
    return qr;
}

} // namespace studiocam
