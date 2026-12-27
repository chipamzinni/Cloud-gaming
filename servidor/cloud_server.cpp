// cloud_server.cpp
// Cloud gaming custo zero: motor 3D por CPU + servidor de streaming para o navegador do celular.
//
// Fluxo:  motor (threads fixas nos núcleos) -> quadro RGBA -> codificador JPEG próprio
//         -> HTTP (MJPEG) -> página no celular  <- toques (arrastar = girar a câmera)
//
// Sem bibliotecas externas: só o compilador. Compilar:
//   Linux x86:  g++ -O3 -march=native -std=c++17 -pthread cloud_server.cpp -o cloud_server
//   Linux ARM:  g++ -O3 -mcpu=native  -std=c++17 -pthread cloud_server.cpp -o cloud_server
//
// Usar:  ./cloud_server [porta] [threads] [fps] [cubos] [qualidade_jpeg] [senha]
//   ./cloud_server 8080 4 30 400 60
// Depois abra no celular:  http://IP_DO_SERVIDOR:8080/?k=SENHA   (a senha aparece ao iniciar)

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <random>
#include <string>
#include <thread>
#include <vector>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <unistd.h>
#ifdef __linux__
#include <pthread.h>
#include <sched.h>
#include <sys/mman.h>
#endif

constexpr int W = 1280;
constexpr int H = 720;
constexpr int TILE = 64;
constexpr int TILES_X = (W + TILE - 1) / TILE;
constexpr int TILES_Y = (H + TILE - 1) / TILE;
constexpr int NUM_TILES = TILES_X * TILES_Y;
constexpr int TRIS_PER_CUBE = 12;
constexpr int CUBES_PER_CHUNK = 16;
constexpr uint32_t BG_COLOR = 0xFF2A1A10;

using Clock = std::chrono::steady_clock;

// =====================================================================================
//  Codificador JPEG baseline (4:2:0), sem dependências
// =====================================================================================
namespace jpg {

static const uint8_t ZZ[64] = {0,  1,  8,  16, 9,  2,  3,  10, 17, 24, 32, 25, 18, 11, 4,  5,
                               12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6,  7,  14, 21, 28,
                               35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51,
                               58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63};
static const uint8_t QBASE[64] = {16, 11, 10, 16, 24,  40,  51,  61,  12, 12, 14, 19, 26,  58,  60,  55,
                                  14, 13, 16, 24, 40,  57,  69,  56,  14, 17, 22, 29, 51,  87,  80,  62,
                                  18, 22, 37, 56, 68,  109, 103, 77,  24, 35, 55, 64, 81,  104, 113, 92,
                                  49, 64, 78, 87, 103, 121, 120, 101, 72, 92, 95, 98, 112, 100, 103, 99};
static const uint8_t DC_BITS[16] = {0, 1, 5, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0};
static const uint8_t DC_VALS[12] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11};
static const uint8_t AC_BITS[16] = {0, 2, 1, 3, 3, 2, 4, 3, 5, 5, 4, 4, 0, 0, 1, 0x7d};
static const uint8_t AC_VALS[162] = {
    0x01, 0x02, 0x03, 0x00, 0x04, 0x11, 0x05, 0x12, 0x21, 0x31, 0x41, 0x06, 0x13, 0x51, 0x61, 0x07,
    0x22, 0x71, 0x14, 0x32, 0x81, 0x91, 0xa1, 0x08, 0x23, 0x42, 0xb1, 0xc1, 0x15, 0x52, 0xd1, 0xf0,
    0x24, 0x33, 0x62, 0x72, 0x82, 0x09, 0x0a, 0x16, 0x17, 0x18, 0x19, 0x1a, 0x25, 0x26, 0x27, 0x28,
    0x29, 0x2a, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3a, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49,
    0x4a, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5a, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69,
    0x6a, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7a, 0x83, 0x84, 0x85, 0x86, 0x87, 0x88, 0x89,
    0x8a, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98, 0x99, 0x9a, 0xa2, 0xa3, 0xa4, 0xa5, 0xa6, 0xa7,
    0xa8, 0xa9, 0xaa, 0xb2, 0xb3, 0xb4, 0xb5, 0xb6, 0xb7, 0xb8, 0xb9, 0xba, 0xc2, 0xc3, 0xc4, 0xc5,
    0xc6, 0xc7, 0xc8, 0xc9, 0xca, 0xd2, 0xd3, 0xd4, 0xd5, 0xd6, 0xd7, 0xd8, 0xd9, 0xda, 0xe1, 0xe2,
    0xe3, 0xe4, 0xe5, 0xe6, 0xe7, 0xe8, 0xe9, 0xea, 0xf1, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf8,
    0xf9, 0xfa};

struct Huff {
    uint16_t code[256];
    uint8_t len[256];
};

static void build_huff(const uint8_t* bits, const uint8_t* vals, Huff& h) {
    std::memset(&h, 0, sizeof(h));
    int code = 0, k = 0;
    for (int l = 1; l <= 16; ++l) {
        for (int i = 0; i < bits[l - 1]; ++i) {
            h.code[vals[k]] = (uint16_t)code;
            h.len[vals[k]] = (uint8_t)l;
            ++code;
            ++k;
        }
        code <<= 1;
    }
}

class Encoder {
public:
    explicit Encoder(int quality) {
        build_huff(DC_BITS, DC_VALS, dc_);
        build_huff(AC_BITS, AC_VALS, ac_);
        quality = std::min(100, std::max(1, quality));
        int s = quality < 50 ? 5000 / quality : 200 - quality * 2;
        for (int i = 0; i < 64; ++i) {
            int q = (QBASE[i] * s + 50) / 100;
            q_[i] = std::min(255, std::max(1, q));
            qinv_[i] = 1.0f / (float)q_[i];
        }
        for (int u = 0; u < 8; ++u)
            for (int x = 0; x < 8; ++x) {
                double c = (u == 0) ? std::sqrt(0.125) : 0.5;
                dct_[u][x] = (float)(c * std::cos((2 * x + 1) * u * M_PI / 16.0));
            }
    }

    // rgba: bytes R,G,B,A por pixel. w e h devem ser múltiplos de 16.
    void encode(const uint8_t* rgba, int w, int h, std::vector<uint8_t>& out) {
        out_ = &out;
        out.clear();
        out.reserve(w * h / 6);
        bitbuf_ = 0;
        bitcnt_ = 0;
        header(w, h);
        int pdc[3] = {0, 0, 0};
        float Y[16][16], Cb[16][16], Cr[16][16];
        float cb8[64], cr8[64], yb[64];
        for (int my = 0; my < h; my += 16) {
            for (int mx = 0; mx < w; mx += 16) {
                for (int y = 0; y < 16; ++y) {
                    const uint8_t* p = rgba + ((size_t)(my + y) * w + mx) * 4;
                    for (int x = 0; x < 16; ++x) {
                        float r = p[x * 4], g = p[x * 4 + 1], b = p[x * 4 + 2];
                        Y[y][x] = 0.299f * r + 0.587f * g + 0.114f * b - 128.0f;
                        Cb[y][x] = -0.168736f * r - 0.331264f * g + 0.5f * b;
                        Cr[y][x] = 0.5f * r - 0.418688f * g - 0.081312f * b;
                    }
                }
                for (int by = 0; by < 2; ++by)
                    for (int bx = 0; bx < 2; ++bx) {
                        for (int y = 0; y < 8; ++y)
                            for (int x = 0; x < 8; ++x) yb[y * 8 + x] = Y[by * 8 + y][bx * 8 + x];
                        block(yb, pdc[0]);
                    }
                for (int y = 0; y < 8; ++y)
                    for (int x = 0; x < 8; ++x) {
                        cb8[y * 8 + x] = 0.25f * (Cb[2 * y][2 * x] + Cb[2 * y][2 * x + 1] + Cb[2 * y + 1][2 * x] + Cb[2 * y + 1][2 * x + 1]);
                        cr8[y * 8 + x] = 0.25f * (Cr[2 * y][2 * x] + Cr[2 * y][2 * x + 1] + Cr[2 * y + 1][2 * x] + Cr[2 * y + 1][2 * x + 1]);
                    }
                block(cb8, pdc[1]);
                block(cr8, pdc[2]);
            }
        }
        if (bitcnt_ > 0) put((1u << (8 - bitcnt_)) - 1, 8 - bitcnt_);  // completa o último byte com 1s
        out.push_back(0xFF);
        out.push_back(0xD9);
    }

private:
    Huff dc_, ac_;
    int q_[64];
    float qinv_[64];
    float dct_[8][8];
    std::vector<uint8_t>* out_ = nullptr;
    uint32_t bitbuf_ = 0;
    int bitcnt_ = 0;

    void w8(int v) { out_->push_back((uint8_t)v); }
    void w16(int v) { w8(v >> 8); w8(v & 0xFF); }

    void header(int w, int h) {
        w8(0xFF); w8(0xD8);  // SOI
        w8(0xFF); w8(0xDB); w16(67); w8(0);  // DQT (tabela 0, ordem zigzag)
        for (int i = 0; i < 64; ++i) w8(q_[ZZ[i]]);
        w8(0xFF); w8(0xC0); w16(17); w8(8); w16(h); w16(w); w8(3);  // SOF0
        w8(1); w8(0x22); w8(0);  // Y: amostragem 2x2
        w8(2); w8(0x11); w8(0);  // Cb
        w8(3); w8(0x11); w8(0);  // Cr
        w8(0xFF); w8(0xC4); w16(2 + 17 + 12); w8(0x00);  // DHT DC
        for (int i = 0; i < 16; ++i) w8(DC_BITS[i]);
        for (int i = 0; i < 12; ++i) w8(DC_VALS[i]);
        w8(0xFF); w8(0xC4); w16(2 + 17 + 162); w8(0x10);  // DHT AC
        for (int i = 0; i < 16; ++i) w8(AC_BITS[i]);
        for (int i = 0; i < 162; ++i) w8(AC_VALS[i]);
        w8(0xFF); w8(0xDA); w16(12); w8(3);  // SOS
        w8(1); w8(0x00); w8(2); w8(0x00); w8(3); w8(0x00);
        w8(0); w8(63); w8(0);
    }

    void put(uint32_t bits, int n) {
        if (n == 0) return;
        bitbuf_ = (bitbuf_ << n) | (bits & ((1u << n) - 1));
        bitcnt_ += n;
        while (bitcnt_ >= 8) {
            uint8_t b = (uint8_t)((bitbuf_ >> (bitcnt_ - 8)) & 0xFF);
            out_->push_back(b);
            if (b == 0xFF) out_->push_back(0);
            bitcnt_ -= 8;
        }
    }

    static int nbits(int v) {
        v = v < 0 ? -v : v;
        int n = 0;
        while (v) { ++n; v >>= 1; }
        return n;
    }

    void block(const float* in, int& prev_dc) {
        float t[64], f[64];
        for (int r = 0; r < 8; ++r)
            for (int v = 0; v < 8; ++v) {
                float s = 0;
                for (int c = 0; c < 8; ++c) s += in[r * 8 + c] * dct_[v][c];
                t[r * 8 + v] = s;
            }
        for (int u = 0; u < 8; ++u)
            for (int v = 0; v < 8; ++v) {
                float s = 0;
                for (int r = 0; r < 8; ++r) s += dct_[u][r] * t[r * 8 + v];
                f[u * 8 + v] = s;
            }
        int z[64];
        for (int k = 0; k < 64; ++k) z[k] = (int)std::lround(f[ZZ[k]] * qinv_[ZZ[k]]);

        int diff = z[0] - prev_dc;
        prev_dc = z[0];
        int cat = nbits(diff);
        put(dc_.code[cat], dc_.len[cat]);
        if (cat) put((uint32_t)(diff < 0 ? diff - 1 : diff), cat);

        int zeros = 0;
        for (int k = 1; k < 64; ++k) {
            if (z[k] == 0) { ++zeros; continue; }
            while (zeros > 15) { put(ac_.code[0xF0], ac_.len[0xF0]); zeros -= 16; }
            int c = nbits(z[k]);
            int sym = (zeros << 4) | c;
            put(ac_.code[sym], ac_.len[sym]);
            put((uint32_t)(z[k] < 0 ? z[k] - 1 : z[k]), c);
            zeros = 0;
        }
        if (zeros > 0) put(ac_.code[0x00], ac_.len[0x00]);  // EOB
    }
};

}  // namespace jpg

// =====================================================================================
//  Memória (pool) e cena
// =====================================================================================
static void* pool_alloc(size_t bytes) {
    const size_t align = 2u * 1024 * 1024;
    size_t size = (bytes + align - 1) / align * align;
    void* p = std::aligned_alloc(align, size);
    if (!p) { std::fprintf(stderr, "sem memoria\n"); std::exit(1); }
#ifdef MADV_HUGEPAGE
    madvise(p, size, MADV_HUGEPAGE);
#endif
    std::memset(p, 0, size);
    return p;
}

struct TriBuffer {
    float *x0, *y0, *x1, *y1, *x2, *y2, *z;
    int *minx, *maxx, *miny, *maxy;
    uint32_t* color;
    void init(int n) {
        auto f = [&]() { return static_cast<float*>(pool_alloc(sizeof(float) * n)); };
        auto i = [&]() { return static_cast<int*>(pool_alloc(sizeof(int) * n)); };
        x0 = f(); y0 = f(); x1 = f(); y1 = f(); x2 = f(); y2 = f(); z = f();
        minx = i(); maxx = i(); miny = i(); maxy = i();
        color = static_cast<uint32_t*>(pool_alloc(sizeof(uint32_t) * n));
        for (int k = 0; k < n; ++k) { minx[k] = 1; maxx[k] = 0; miny[k] = 1; maxy[k] = 0; }
    }
};

struct App {
    // configuração
    int port = 8080, threads = 1, cubes = 400, fps = 30, quality = 60;
    std::string token;

    // motor
    TriBuffer tris;
    uint32_t* color_buf = nullptr;
    float* depth_buf = nullptr;
    std::atomic<int> chunk_counter{0}, tile_counter{0};
    int num_chunks = 0, cols = 1;
    float base_dist = 10.0f, angle = 0.0f;
    long frame_index = 0;
    float cam_yaw = 0.0f, cam_pitch = 0.45f, zoom = 1.0f;

    // controle (preenchido pelas conexões HTTP, consumido uma vez por quadro)
    std::atomic<int> in_dx{0}, in_dy{0}, in_dz{0};

    // quadro pronto -> codificador
    std::mutex snap_m;
    std::condition_variable snap_cv;
    std::vector<uint8_t> snap;
    uint64_t snap_seq = 0;

    // JPEG pronto -> clientes
    std::mutex jpg_m;
    std::condition_variable jpg_cv;
    std::vector<uint8_t> jpg;
    uint64_t jpg_seq = 0;

    // estado
    std::atomic<bool> running{true};
    bool quit = false;
    std::atomic<int> enc_us{0};
    std::atomic<int> clients{0};
};
static App* g_app = nullptr;

struct V3 { float x, y, z; };

static inline V3 rotate(V3 v, float ay, float ax) {
    float cy = std::cos(ay), sy = std::sin(ay);
    float x1 = v.x * cy + v.z * sy;
    float z1 = -v.x * sy + v.z * cy;
    float cx = std::cos(ax), sx = std::sin(ax);
    return {x1, v.y * cx - z1 * sx, v.y * sx + z1 * cx};
}

static inline uint32_t shade(int cube, float light) {
    float r = 0.35f + 0.65f * (0.5f + 0.5f * std::sin(cube * 0.37f));
    float g = 0.35f + 0.65f * (0.5f + 0.5f * std::sin(cube * 0.37f + 2.1f));
    float b = 0.35f + 0.65f * (0.5f + 0.5f * std::sin(cube * 0.37f + 4.2f));
    auto c = [&](float v) { return (uint32_t)std::min(255.0f, std::max(0.0f, v * light * 255.0f)); };
    return 0xFF000000u | (c(b) << 16) | (c(g) << 8) | c(r);
}

// fase A: geometria (cada thread pega blocos de cubos)
static void transform_chunk(App& e, int chunk) {
    const float focal = 900.0f, cx = W * 0.5f, cy = H * 0.5f, spacing = 1.7f;
    const V3 light = {0.4f, 0.7f, -0.6f};
    const float dist = e.base_dist * e.zoom;
    int c0 = chunk * CUBES_PER_CHUNK, c1 = std::min(c0 + CUBES_PER_CHUNK, e.cubes);
    for (int c = c0; c < c1; ++c) {
        TriBuffer& t = e.tris;
        int base = c * TRIS_PER_CUBE;
        for (int k = 0; k < TRIS_PER_CUBE; ++k) { t.minx[base + k] = 1; t.maxx[base + k] = 0; }
        int gx = c % e.cols, gy = c / e.cols;
        V3 center = {(gx - e.cols * 0.5f) * spacing, (gy - e.cols * 0.5f) * spacing, 0.0f};
        float ay = e.angle + c * 0.13f, ax = e.angle * 0.6f + c * 0.07f;
        int slot = 0;
        for (int axis = 0; axis < 3; ++axis) {
            for (int sgn = -1; sgn <= 1; sgn += 2) {
                V3 n = {0, 0, 0};
                (&n.x)[axis] = (float)sgn;
                V3 nr = rotate(rotate(n, ay, ax), e.cam_yaw, e.cam_pitch);
                int b = (axis + 1) % 3, cc = (axis + 2) % 3;
                static const int sb[4] = {-1, 1, 1, -1}, sc[4] = {-1, -1, 1, 1};
                V3 p[4], fc = {0, 0, 0};
                for (int i = 0; i < 4; ++i) {
                    V3 l = {0, 0, 0};
                    (&l.x)[axis] = 0.5f * sgn;
                    (&l.x)[b] = 0.5f * sb[i];
                    (&l.x)[cc] = 0.5f * sc[i];
                    V3 r = rotate(l, ay, ax);
                    V3 world = {r.x + center.x, r.y + center.y, r.z + center.z};
                    V3 cam = rotate(world, e.cam_yaw, e.cam_pitch);
                    p[i] = {cam.x, cam.y, cam.z + dist};
                    fc.x += p[i].x * 0.25f; fc.y += p[i].y * 0.25f; fc.z += p[i].z * 0.25f;
                }
                if (nr.x * fc.x + nr.y * fc.y + nr.z * fc.z >= 0.0f) continue;  // face de costas
                if (p[0].z < 0.5f || p[1].z < 0.5f || p[2].z < 0.5f || p[3].z < 0.5f) continue;
                float lum = std::max(0.0f, -(nr.x * light.x + nr.y * light.y + nr.z * light.z)) * 0.8f + 0.2f;
                uint32_t col = shade(c, lum);
                float sxp[4], syp[4];
                for (int i = 0; i < 4; ++i) {
                    float inv = focal / p[i].z;
                    sxp[i] = cx + p[i].x * inv;
                    syp[i] = cy - p[i].y * inv;
                }
                static const int idx[2][3] = {{0, 1, 2}, {0, 2, 3}};
                for (int q = 0; q < 2; ++q) {
                    float ax_ = sxp[idx[q][0]], ay_ = syp[idx[q][0]];
                    float bx_ = sxp[idx[q][1]], by_ = syp[idx[q][1]];
                    float cx_ = sxp[idx[q][2]], cy_ = syp[idx[q][2]];
                    float area = (bx_ - ax_) * (cy_ - ay_) - (by_ - ay_) * (cx_ - ax_);
                    if (std::fabs(area) < 0.01f) continue;
                    if (area < 0.0f) { std::swap(bx_, cx_); std::swap(by_, cy_); }
                    int s = base + slot++;
                    t.x0[s] = ax_; t.y0[s] = ay_; t.x1[s] = bx_; t.y1[s] = by_; t.x2[s] = cx_; t.y2[s] = cy_;
                    t.z[s] = (p[idx[q][0]].z + p[idx[q][1]].z + p[idx[q][2]].z) * (1.0f / 3.0f);
                    t.color[s] = col;
                    t.minx[s] = std::max(0, (int)std::floor(std::min({ax_, bx_, cx_})));
                    t.maxx[s] = std::min(W - 1, (int)std::ceil(std::max({ax_, bx_, cx_})));
                    t.miny[s] = std::max(0, (int)std::floor(std::min({ay_, by_, cy_})));
                    t.maxy[s] = std::min(H - 1, (int)std::ceil(std::max({ay_, by_, cy_})));
                }
            }
        }
    }
}

// fase B: pixels (cada thread pega blocos 64x64)
static void render_tile(App& e, int tile) {
    const int tx0 = (tile % TILES_X) * TILE, ty0 = (tile / TILES_X) * TILE;
    const int tx1 = std::min(tx0 + TILE, W) - 1, ty1 = std::min(ty0 + TILE, H) - 1;
    for (int y = ty0; y <= ty1; ++y) {
        uint32_t* crow = e.color_buf + (size_t)y * W;
        float* drow = e.depth_buf + (size_t)y * W;
        for (int x = tx0; x <= tx1; ++x) { crow[x] = BG_COLOR; drow[x] = 1e30f; }
    }
    const TriBuffer& t = e.tris;
    const int n = e.cubes * TRIS_PER_CUBE;
    for (int i = 0; i < n; ++i) {
        if (t.minx[i] > tx1 || t.maxx[i] < tx0 || t.miny[i] > ty1 || t.maxy[i] < ty0) continue;
        const float X[3] = {t.x0[i], t.x1[i], t.x2[i]}, Y[3] = {t.y0[i], t.y1[i], t.y2[i]};
        float A[3], B[3], C[3];
        for (int k = 0; k < 3; ++k) {
            int j = (k + 1) % 3;
            A[k] = -(Y[j] - Y[k]);
            B[k] = (X[j] - X[k]);
            C[k] = -(X[j] - X[k]) * Y[k] + (Y[j] - Y[k]) * X[k];
        }
        const float z = t.z[i];
        const uint32_t col = t.color[i];
        const int ya = std::max(ty0, t.miny[i]), yb = std::min(ty1, t.maxy[i]);
        for (int y = ya; y <= yb; ++y) {
            const float py = y + 0.5f;
            int xlo = std::max(tx0, t.minx[i]), xhi = std::min(tx1, t.maxx[i]);
            bool empty = false;
            for (int k = 0; k < 3; ++k) {
                float K = B[k] * py + C[k] + 0.5f * A[k];
                if (A[k] > 0.0f) xlo = std::max(xlo, (int)std::ceil(-K / A[k]));
                else if (A[k] < 0.0f) xhi = std::min(xhi, (int)std::floor(-K / A[k]));
                else if (K < 0.0f) empty = true;
            }
            if (empty || xlo > xhi) continue;
            uint32_t* crow = e.color_buf + (size_t)y * W;
            float* drow = e.depth_buf + (size_t)y * W;
            for (int x = xlo; x <= xhi; ++x) {
                float d = drow[x];
                bool m = z < d;
                drow[x] = m ? z : d;
                crow[x] = m ? col : crow[x];
            }
        }
    }
}

// =====================================================================================
//  Threads do motor: afinidade + barreira própria (compila em C++17)
// =====================================================================================
static void pin_to_core(int slot) {
#ifdef __linux__
    cpu_set_t allowed;
    CPU_ZERO(&allowed);
    if (sched_getaffinity(0, sizeof(allowed), &allowed) != 0) return;
    int seen = 0;
    for (int cpu = 0; cpu < CPU_SETSIZE; ++cpu) {
        if (!CPU_ISSET(cpu, &allowed)) continue;
        if (seen++ == slot) {
            cpu_set_t one;
            CPU_ZERO(&one);
            CPU_SET(cpu, &one);
            pthread_setaffinity_np(pthread_self(), sizeof(one), &one);
            return;
        }
    }
#else
    (void)slot;
#endif
}

// executada por UMA thread quando todas terminam uma fase; a cada 2 fases = 1 quadro pronto
struct PhaseDone {
    App* e;
    int phase = 0;
    Clock::time_point next = Clock::now();
    Clock::time_point stat_t = Clock::now();
    long stat_frames = 0;

    void operator()() {
        e->chunk_counter.store(0);
        e->tile_counter.store(0);
        if (++phase % 2 != 0) return;

        // 1) entrega o quadro ao codificador
        {
            std::lock_guard<std::mutex> lk(e->snap_m);
            std::memcpy(e->snap.data(), e->color_buf, sizeof(uint32_t) * W * H);
            ++e->snap_seq;
        }
        e->snap_cv.notify_one();

        // 2) aplica os toques recebidos desde o último quadro
        int dx = e->in_dx.exchange(0), dy = e->in_dy.exchange(0), dz = e->in_dz.exchange(0);
        e->cam_yaw += dx * 0.006f;
        e->cam_pitch = std::min(1.4f, std::max(-1.4f, e->cam_pitch + dy * 0.006f));
        e->zoom = std::min(2.5f, std::max(0.75f, e->zoom * std::exp(-dz * 0.002f)));

        ++e->frame_index;
        e->angle = e->frame_index * 0.02f;

        // 3) estatística a cada 2 s
        ++stat_frames;
        auto now = Clock::now();
        double dt = std::chrono::duration<double>(now - stat_t).count();
        if (dt >= 2.0) {
            std::fprintf(stderr, "[motor] %.1f FPS | JPEG %.1f ms | clientes: %d\n", stat_frames / dt,
                         e->enc_us.load() / 1000.0, e->clients.load());
            stat_t = now;
            stat_frames = 0;
        }

        // 4) mantém o ritmo (fps alvo)
        auto step = std::chrono::microseconds(1000000 / std::max(1, e->fps));
        if (next < now - std::chrono::milliseconds(100)) next = now;
        next += step;
        if (now < next) std::this_thread::sleep_until(next);

        e->quit = !e->running.load();
    }
};

class FrameBarrier {
    std::mutex m;
    std::condition_variable cv;
    int count, waiting = 0;
    unsigned generation = 0;
    PhaseDone done;

public:
    FrameBarrier(int n, PhaseDone d) : count(n), done(d) {}
    void arrive_and_wait() {
        std::unique_lock<std::mutex> lk(m);
        unsigned g = generation;
        if (++waiting == count) {
            waiting = 0;
            done();
            ++generation;
            cv.notify_all();
        } else {
            cv.wait(lk, [&] { return g != generation; });
        }
    }
};

static void worker(App& e, FrameBarrier& bar, int id) {
    pin_to_core(id);
    for (;;) {
        int c;
        while ((c = e.chunk_counter.fetch_add(1)) < e.num_chunks) transform_chunk(e, c);
        bar.arrive_and_wait();
        int t;
        while ((t = e.tile_counter.fetch_add(1)) < NUM_TILES) render_tile(e, t);
        bar.arrive_and_wait();
        if (e.quit) break;
    }
}

// thread do codificador: pega o quadro mais recente e gera o JPEG (pula quadros se atrasar)
static void encoder_thread(App& e) {
    jpg::Encoder enc(e.quality);
    std::vector<uint8_t> local(sizeof(uint32_t) * W * H), out;
    uint64_t last = 0;
    while (e.running.load()) {
        {
            std::unique_lock<std::mutex> lk(e.snap_m);
            e.snap_cv.wait_for(lk, std::chrono::milliseconds(200), [&] { return e.snap_seq != last || !e.running.load(); });
            if (e.snap_seq == last) continue;
            last = e.snap_seq;
            std::memcpy(local.data(), e.snap.data(), local.size());
        }
        if (e.clients.load() == 0) continue;  // ninguém assistindo: não gasta CPU codificando
        auto t0 = Clock::now();
        enc.encode(local.data(), W, H, out);
        e.enc_us.store((int)std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - t0).count());
        {
            std::lock_guard<std::mutex> lk(e.jpg_m);
            e.jpg = out;
            ++e.jpg_seq;
        }
        e.jpg_cv.notify_all();
    }
}

// =====================================================================================
//  Servidor HTTP mínimo (página, /stream em MJPEG, /input)
// =====================================================================================
static const char* PAGE = R"HTML(<!doctype html>
<html lang="pt-br"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1,user-scalable=no">
<title>Cloud Game</title>
<style>
html,body{margin:0;height:100%;background:#000;overflow:hidden;touch-action:none;-webkit-user-select:none;user-select:none}
img{width:100%;height:100%;object-fit:contain;display:block;pointer-events:none}
.b{position:fixed;right:14px;bottom:14px;display:flex;gap:10px}
button{width:58px;height:58px;border-radius:29px;border:0;font-size:30px;background:#ffffff40;color:#fff}
#s{position:fixed;left:10px;top:8px;color:#fff9;font:12px sans-serif}
</style></head><body>
<img id="v" alt=""><div id="s">arraste para girar</div>
<div class="b"><button id="m">&minus;</button><button id="p">+</button></div>
<script>
const k=new URLSearchParams(location.search).get('k')||'';
const v=document.getElementById('v');
function conectar(){v.src='/stream?k='+encodeURIComponent(k)+'&t='+Date.now();}
v.onerror=()=>setTimeout(conectar,1000);conectar();
let ax=0,ay=0,az=0,last=null,busy=false;
function enviar(){
  if(busy||(!ax&&!ay&&!az))return;busy=true;
  const u='/input?k='+encodeURIComponent(k)+'&dx='+Math.round(ax)+'&dy='+Math.round(ay)+'&dz='+Math.round(az);
  ax=ay=az=0;fetch(u).catch(()=>{}).finally(()=>{busy=false});
}
setInterval(enviar,40);
addEventListener('pointerdown',e=>{last=[e.clientX,e.clientY]});
addEventListener('pointermove',e=>{if(!last)return;ax+=e.clientX-last[0];ay+=e.clientY-last[1];last=[e.clientX,e.clientY]});
addEventListener('pointerup',()=>{last=null});
addEventListener('pointercancel',()=>{last=null});
for(const [id,d] of [['m',-150],['p',150]]){
  const b=document.getElementById(id);
  b.addEventListener('pointerdown',e=>{e.stopPropagation();az+=d});
}
</script></body></html>)HTML";

static bool send_all(int fd, const void* data, size_t len) {
    const char* p = static_cast<const char*>(data);
    while (len > 0) {
        ssize_t n = ::send(fd, p, len, MSG_NOSIGNAL);
        if (n <= 0) return false;
        p += n;
        len -= (size_t)n;
    }
    return true;
}

static std::string query_get(const std::string& q, const std::string& key) {
    size_t pos = 0;
    while (pos < q.size()) {
        size_t amp = q.find('&', pos);
        std::string kv = q.substr(pos, amp == std::string::npos ? std::string::npos : amp - pos);
        size_t eq = kv.find('=');
        if (eq != std::string::npos && kv.substr(0, eq) == key) return kv.substr(eq + 1);
        if (amp == std::string::npos) break;
        pos = amp + 1;
    }
    return "";
}

static void reply(int fd, const char* status, const char* type, const std::string& body) {
    char head[256];
    int n = std::snprintf(head, sizeof(head),
                          "HTTP/1.1 %s\r\nContent-Type: %s\r\nContent-Length: %zu\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n",
                          status, type, body.size());
    send_all(fd, head, (size_t)n);
    if (!body.empty()) send_all(fd, body.data(), body.size());
}

static void handle_client(int fd) {
    App& e = *g_app;
    timeval tv{5, 0};
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    char buf[4096];
    ssize_t n = ::recv(fd, buf, sizeof(buf) - 1, 0);
    if (n <= 0) { ::close(fd); return; }
    buf[n] = 0;
    std::string req(buf);
    size_t sp1 = req.find(' '), sp2 = req.find(' ', sp1 + 1);
    if (req.compare(0, 4, "GET ") != 0 || sp2 == std::string::npos) {
        reply(fd, "400 Bad Request", "text/plain", "bad request");
        ::close(fd);
        return;
    }
    std::string target = req.substr(sp1 + 1, sp2 - sp1 - 1);
    std::string path = target, query;
    size_t qm = target.find('?');
    if (qm != std::string::npos) { path = target.substr(0, qm); query = target.substr(qm + 1); }

    if (query_get(query, "k") != e.token) {
        reply(fd, "403 Forbidden", "text/plain", "senha invalida");
        ::close(fd);
        return;
    }

    if (path == "/") {
        reply(fd, "200 OK", "text/html; charset=utf-8", PAGE);
    } else if (path == "/input") {
        e.in_dx += std::atoi(query_get(query, "dx").c_str());
        e.in_dy += std::atoi(query_get(query, "dy").c_str());
        e.in_dz += std::atoi(query_get(query, "dz").c_str());
        reply(fd, "204 No Content", "text/plain", "");
    } else if (path == "/stream") {
        int one = 1;
        setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
        const char* head =
            "HTTP/1.1 200 OK\r\nContent-Type: multipart/x-mixed-replace; boundary=frame\r\n"
            "Cache-Control: no-store\r\nConnection: close\r\n\r\n";
        if (send_all(fd, head, std::strlen(head))) {
            ++e.clients;
            uint64_t last = 0;
            std::vector<uint8_t> local;
            while (e.running.load()) {
                {
                    std::unique_lock<std::mutex> lk(e.jpg_m);
                    if (!e.jpg_cv.wait_for(lk, std::chrono::seconds(2), [&] { return e.jpg_seq != last || !e.running.load(); })) {
                        continue;
                    }
                    if (!e.running.load()) break;
                    last = e.jpg_seq;
                    local = e.jpg;
                }
                char part[128];
                int pn = std::snprintf(part, sizeof(part), "--frame\r\nContent-Type: image/jpeg\r\nContent-Length: %zu\r\n\r\n", local.size());
                if (!send_all(fd, part, (size_t)pn) || !send_all(fd, local.data(), local.size()) || !send_all(fd, "\r\n", 2)) break;
            }
            --e.clients;
        }
    } else {
        reply(fd, "404 Not Found", "text/plain", "nao encontrado");
    }
    ::close(fd);
}

static void server_thread(int port) {
    int s = ::socket(AF_INET, SOCK_STREAM, 0);
    int one = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons((uint16_t)port);
    if (::bind(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0 || ::listen(s, 16) != 0) {
        std::fprintf(stderr, "Nao consegui abrir a porta %d (ja esta em uso?)\n", port);
        std::_Exit(1);
    }
    while (g_app->running.load()) {
        int fd = ::accept(s, nullptr, nullptr);
        if (fd < 0) continue;
        std::thread(handle_client, fd).detach();
    }
}

static void on_signal(int) { if (g_app) g_app->running.store(false); }

int main(int argc, char** argv) {
    static App app;
    g_app = &app;
    app.port = argc > 1 ? std::atoi(argv[1]) : 8080;
    app.threads = argc > 2 ? std::max(1, std::atoi(argv[2])) : (int)std::max(1u, std::thread::hardware_concurrency());
    app.fps = argc > 3 ? std::max(1, std::atoi(argv[3])) : 30;
    app.cubes = argc > 4 ? std::max(1, std::atoi(argv[4])) : 400;
    app.quality = argc > 5 ? std::atoi(argv[5]) : 60;
    if (argc > 6) {
        app.token = argv[6];
    } else {
        std::random_device rd;
        char tmp[16];
        std::snprintf(tmp, sizeof(tmp), "%08x", rd());
        app.token = tmp;
    }
    long max_frames = getenv("MAX_FRAMES") ? std::atol(getenv("MAX_FRAMES")) : 0;  // só para testes

    std::signal(SIGINT, on_signal);
    std::signal(SIGTERM, on_signal);
    std::signal(SIGPIPE, SIG_IGN);

    app.cols = (int)std::ceil(std::sqrt((double)app.cubes));
    app.base_dist = std::max(10.0f, app.cols * 1.9f);
    app.num_chunks = (app.cubes + CUBES_PER_CHUNK - 1) / CUBES_PER_CHUNK;
    app.tris.init(app.cubes * TRIS_PER_CUBE);
    app.color_buf = static_cast<uint32_t*>(pool_alloc(sizeof(uint32_t) * W * H));
    app.depth_buf = static_cast<float*>(pool_alloc(sizeof(float) * W * H));
    app.snap.resize(sizeof(uint32_t) * W * H);

    std::fprintf(stderr, "Cloud game: %dx%d | %d threads | %d FPS alvo | %d cubos | JPEG q%d\n", W, H, app.threads, app.fps, app.cubes, app.quality);
    std::fprintf(stderr, "Abra no celular:  http://IP_DO_SERVIDOR:%d/?k=%s\n", app.port, app.token.c_str());

    std::thread(server_thread, app.port).detach();
    std::thread enc(encoder_thread, std::ref(app));

    FrameBarrier bar(app.threads, PhaseDone{&app});
    std::vector<std::thread> pool;
    for (int i = 1; i < app.threads; ++i) pool.emplace_back(worker, std::ref(app), std::ref(bar), i);

    if (max_frames > 0) {  // modo teste: encerra sozinho
        std::thread([max_frames] { App& app = *g_app;
            while (app.frame_index < max_frames && app.running.load()) std::this_thread::sleep_for(std::chrono::milliseconds(50));
            app.running.store(false);
        }).detach();
    }

    worker(app, bar, 0);
    for (auto& t : pool) t.join();
    app.running.store(false);
    app.snap_cv.notify_all();
    app.jpg_cv.notify_all();
    enc.join();
    std::fprintf(stderr, "Encerrado.\n");
    std::fflush(stderr);
    std::_Exit(0);
}
