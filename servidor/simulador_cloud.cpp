// simulador_cloud.cpp
// Simulador de jogos na nuvem: cola no OneCompiler e executa. Nao mostra video.
//
// Ele roda cargas SINTETICAS (nao sao os jogos de verdade) de 4 tipos de jogo
// e mede quanto o servidor aguenta, em dois modos:
//   A) Tudo no servidor + video: simula o jogo, desenha por CPU, comprime em JPEG
//   B) Servidor pensa, celular desenha: so a simulacao (fisica/IA) + dados de posicao
// No fim estima quantos nucleos faltam para chegar a 30 FPS.
//
// Compilar: g++ -O2 -std=c++17 -pthread simulador_cloud.cpp -o simulador_cloud
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#ifdef __linux__
#include <pthread.h>
#include <sched.h>
#endif

using Clock = std::chrono::steady_clock;
static double ms_desde(Clock::time_point t0) { return std::chrono::duration<double, std::milli>(Clock::now() - t0).count(); }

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
//  Grupo de threads (fixas nos nucleos) que divide o trabalho em blocos
// =====================================================================================
static void fixar_no_nucleo(int slot) {
#ifdef __linux__
    cpu_set_t ok;
    CPU_ZERO(&ok);
    if (sched_getaffinity(0, sizeof(ok), &ok) != 0) return;
    int visto = 0;
    for (int cpu = 0; cpu < CPU_SETSIZE; ++cpu) {
        if (!CPU_ISSET(cpu, &ok)) continue;
        if (visto++ == slot) {
            cpu_set_t um;
            CPU_ZERO(&um);
            CPU_SET(cpu, &um);
            pthread_setaffinity_np(pthread_self(), sizeof(um), &um);
            return;
        }
    }
#else
    (void)slot;
#endif
}

class Grupo {
public:
    explicit Grupo(int n) : n_(std::max(1, n)) {
        for (int i = 1; i < n_; ++i) th_.emplace_back([this, i] { laco(i); });
    }
    ~Grupo() {
        { std::lock_guard<std::mutex> lk(m_); parar_ = true; }
        cv_ini_.notify_all();
        for (auto& t : th_) t.join();
    }
    int n() const { return n_; }
    void rodar(int blocos, const std::function<void(int)>& f) {
        if (n_ == 1 || blocos <= 1) { for (int i = 0; i < blocos; ++i) f(i); return; }
        {
            std::lock_guard<std::mutex> lk(m_);
            job_ = &f; total_ = blocos; prox_.store(0); pend_ = n_ - 1; ++ger_;
        }
        cv_ini_.notify_all();
        int i;
        while ((i = prox_.fetch_add(1)) < blocos) f(i);
        std::unique_lock<std::mutex> lk(m_);
        cv_fim_.wait(lk, [&] { return pend_ == 0; });
    }
private:
    void laco(int id) {
        fixar_no_nucleo(id);
        unsigned visto = 0;
        for (;;) {
            const std::function<void(int)>* f; int total;
            {
                std::unique_lock<std::mutex> lk(m_);
                cv_ini_.wait(lk, [&] { return parar_ || ger_ != visto; });
                if (parar_) return;
                visto = ger_; f = job_; total = total_;
            }
            int i;
            while ((i = prox_.fetch_add(1)) < total) (*f)(i);
            std::lock_guard<std::mutex> lk(m_);
            if (--pend_ == 0) cv_fim_.notify_one();
        }
    }
    int n_;
    std::vector<std::thread> th_;
    std::mutex m_;
    std::condition_variable cv_ini_, cv_fim_;
    const std::function<void(int)>* job_ = nullptr;
    int total_ = 0, pend_ = 0;
    unsigned ger_ = 0;
    bool parar_ = false;
    std::atomic<int> prox_{0};
};

// =====================================================================================
//  Tipos de jogo (cargas sinteticas)
// =====================================================================================
struct Tipo {
    const char* nome;
    const char* desc;
    int n_total;    // objetos simulados no jogo "de verdade"
    double fracao;  // fracao realmente rodada (o resto e extrapolado, para o teste ser rapido)
    float tam;      // tamanho dos objetos na tela (mais area = mais pixels)
    int ia;         // custo da IA/fisica por vizinho
    int sombra;     // custo de iluminacao por pixel
};
// EDITE AQUI para testar outras cargas. Valores por ordem de grandeza, nao medidos em jogos reais.
static const Tipo TIPOS[4] = {
    {"LEVE", "2D / retro / indie", 500, 1.0, 1.0f, 1, 3},
    {"MEDIO", "3D simples (tipo Minecraft)", 8000, 1.0, 1.6f, 1, 12},
    {"PESADO", "mundo aberto (tipo GTA)", 60000, 0.2, 2.2f, 2, 48},
    {"ULTRA", "AAA moderno (tudo no maximo)", 250000, 0.05, 3.0f, 4, 120},
};

static inline uint32_t h32(uint32_t x) {
    x ^= x >> 16; x *= 0x7feb352dU; x ^= x >> 15; x *= 0x846ca68bU; x ^= x >> 16;
    return x;
}
static inline float rnd01(uint32_t x) { return (h32(x) & 0xFFFFFF) / 16777216.0f; }

// =====================================================================================
//  Uma cena: simulacao (fisica + IA em grade espacial) + desenho por CPU
// =====================================================================================
constexpr int TILE = 64;
constexpr int SLOTS = 12;

struct Cena {
    const Tipo& t;
    int W, H, TX, TY;
    int n;          // objetos realmente simulados
    double k;       // fator de extrapolacao (n_total / n)
    float Lsim, Lren;

    // simulacao (posicoes em dois buffers para nao haver corrida entre threads)
    std::vector<float> px[2], py[2], pz[2], vx, vy, vz;
    int cur = 0, G = 1;
    float cell = 3.0f;
    std::vector<int> cstart, ccur, cidx;
    int frame = 0;
    double serial_ms = 0;  // tempo gasto nas partes que nao dividem entre nucleos

    // desenho
    std::vector<float> x0, y0, x1, y1, x2, y2, tz;
    std::vector<int> bx0, bx1, by0, by1;
    std::vector<uint32_t> tcor;
    std::vector<int> ntri;
    std::vector<int> ex0, ex1, ey0, ey1;
    std::vector<int> tstart, tlist, tcur;
    std::vector<uint32_t> cor;
    std::vector<float> prof;
    std::atomic<long> tris_vis{0};

    // pacote de rede (modo B)
    std::vector<uint16_t> pacote;

    Cena(const Tipo& tipo, int w, int h) : t(tipo), W(w), H(h) {
        TX = (W + TILE - 1) / TILE; TY = (H + TILE - 1) / TILE;
        n = std::max(1, (int)(t.n_total * t.fracao));
        k = (double)t.n_total / n;
        Lsim = std::sqrt((float)n) * 3.0f;
        Lren = std::sqrt((float)t.n_total) * 3.0f;
        G = std::max(1, (int)std::ceil(Lsim / 3.0f));
        cell = Lsim / G;
        for (int b = 0; b < 2; ++b) { px[b].resize(n); py[b].resize(n); pz[b].resize(n); }
        vx.resize(n); vy.resize(n); vz.resize(n);
        for (int i = 0; i < n; ++i) {
            px[0][i] = (rnd01(i * 3 + 1) - 0.5f) * Lsim;
            pz[0][i] = (rnd01(i * 3 + 2) - 0.5f) * Lsim;
            py[0][i] = 0;
            vx[i] = (rnd01(i * 5 + 7) - 0.5f) * 4.0f;
            vz[i] = (rnd01(i * 5 + 9) - 0.5f) * 4.0f;
            vy[i] = 0;
        }
        cstart.assign(G * G + 1, 0); ccur.assign(G * G, 0); cidx.resize(n);
        size_t nt = (size_t)n * SLOTS;
        x0.resize(nt); y0.resize(nt); x1.resize(nt); y1.resize(nt); x2.resize(nt); y2.resize(nt); tz.resize(nt);
        bx0.resize(nt); bx1.resize(nt); by0.resize(nt); by1.resize(nt); tcor.resize(nt);
        ntri.assign(n, 0); ex0.assign(n, 1); ex1.assign(n, 0); ey0.assign(n, 1); ey1.assign(n, 0);
        tstart.assign(TX * TY + 1, 0); tcur.assign(TX * TY, 0);
        cor.assign((size_t)W * H, 0); prof.assign((size_t)W * H, 1e30f);
        pacote.assign((size_t)n * 4, 0);
    }

    int celula(float x, float z) const {
        int cx = std::min(G - 1, std::max(0, (int)((x + Lsim * 0.5f) / cell)));
        int cz = std::min(G - 1, std::max(0, (int)((z + Lsim * 0.5f) / cell)));
        return cz * G + cx;
    }

    // ---------------- simulacao: fisica + IA de separacao entre vizinhos
    void simular(Grupo& g) {
        const float dt = 0.033f;
        const float *X = px[cur].data(), *Z = pz[cur].data();
        float *NX = px[1 - cur].data(), *NY = py[1 - cur].data(), *NZ = pz[1 - cur].data();
        const float *Y = py[cur].data();
        auto sr0 = Clock::now();
        std::fill(cstart.begin(), cstart.end(), 0);
        for (int i = 0; i < n; ++i) ++cstart[celula(X[i], Z[i]) + 1];
        for (int c = 0; c < G * G; ++c) cstart[c + 1] += cstart[c];
        for (int c = 0; c < G * G; ++c) ccur[c] = cstart[c];
        for (int i = 0; i < n; ++i) cidx[ccur[celula(X[i], Z[i])]++] = i;
        serial_ms += ms_desde(sr0);

        const int CH = 256;
        const int blocos = (n + CH - 1) / CH;
        const float r2 = cell * cell, meio = Lsim * 0.5f;
        const int ia = t.ia, fr = frame;
        g.rodar(blocos, [&](int b) {
            int i0 = b * CH, i1 = std::min(n, i0 + CH);
            for (int i = i0; i < i1; ++i) {
                float x = X[i], z = Z[i];
                int c = celula(x, z), cx = c % G, cz = c / G;
                float fx = 0, fz = 0;
                for (int dz = -1; dz <= 1; ++dz) {
                    int zz = cz + dz; if (zz < 0 || zz >= G) continue;
                    for (int dx = -1; dx <= 1; ++dx) {
                        int xx = cx + dx; if (xx < 0 || xx >= G) continue;
                        int cc = zz * G + xx;
                        for (int q = cstart[cc]; q < cstart[cc + 1]; ++q) {
                            int j = cidx[q];
                            if (j == i) continue;
                            float ddx = x - X[j], ddz = z - Z[j];
                            float d2 = ddx * ddx + ddz * ddz;
                            if (d2 < r2 && d2 > 1e-6f) {
                                float d = std::sqrt(d2), w = 0;
                                for (int a = 0; a < ia; ++a) w += 1.0f / (d + 0.1f + a * 0.01f);
                                fx += ddx * w; fz += ddz * w;
                            }
                        }
                    }
                }
                float ax = fx * 0.4f + (rnd01(i * 2654435761u + fr) - 0.5f) * 6.0f;
                float az = fz * 0.4f + (rnd01(i * 40503u + fr * 7 + 3) - 0.5f) * 6.0f;
                float vxn = (vx[i] + ax * dt) * 0.98f, vzn = (vz[i] + az * dt) * 0.98f;
                float v2 = vxn * vxn + vzn * vzn;
                if (v2 > 36.0f) { float s = 6.0f / std::sqrt(v2); vxn *= s; vzn *= s; }
                float nx = x + vxn * dt, nz = z + vzn * dt;
                if (nx < -meio || nx > meio) { vxn = -vxn; nx = std::min(meio, std::max(-meio, nx)); }
                if (nz < -meio || nz > meio) { vzn = -vzn; nz = std::min(meio, std::max(-meio, nz)); }
                float vyn = vy[i] - 9.8f * dt, ny = Y[i] + vyn * dt;
                if (ny < 0) { ny = 0; vyn = (h32(i + fr) & 31) == 0 ? 5.0f : 0.0f; }
                vx[i] = vxn; vz[i] = vzn; vy[i] = vyn;
                NX[i] = nx; NY[i] = ny; NZ[i] = nz;
            }
        });
        cur = 1 - cur;
        ++frame;
    }

    // ---------------- modo B: empacota as posicoes (8 bytes por objeto) para enviar ao celular
    void empacotar(Grupo& g) {
        const int CH = 1024, blocos = (n + CH - 1) / CH;
        g.rodar(blocos, [&](int b) {
            int i0 = b * CH, i1 = std::min(n, i0 + CH);
            for (int i = i0; i < i1; ++i) {
                pacote[i * 4 + 0] = (uint16_t)((px[cur][i] / Lsim + 0.5f) * 65535.0f);
                pacote[i * 4 + 1] = (uint16_t)(std::min(1.0f, py[cur][i] / 20.0f) * 65535.0f);
                pacote[i * 4 + 2] = (uint16_t)((pz[cur][i] / Lsim + 0.5f) * 65535.0f);
                pacote[i * 4 + 3] = (uint16_t)(h32(i) & 0xFFFF);
            }
        });
    }

    // ---------------- desenho por CPU (modo A)
    void geometria(Grupo& g, int quantos) {
        const float esc = Lren / Lsim;
        const float s = Lren / std::sqrt((float)t.n_total) * 0.5f * t.tam;
        const float camy = 0.55f * Lren, camz = -0.85f * Lren;
        const float th = std::atan2(0.55f, 0.85f), sn = std::sin(th), cs = std::cos(th);
        const float foco = 0.8f * W, mx = W * 0.5f, my = H * 0.5f;
        static const int FACE[6][4] = {{0, 2, 6, 4}, {1, 3, 7, 5}, {0, 1, 5, 4}, {2, 3, 7, 6}, {0, 1, 3, 2}, {4, 5, 7, 6}};
        static const float NRM[6][3] = {{-1, 0, 0}, {1, 0, 0}, {0, -1, 0}, {0, 1, 0}, {0, 0, -1}, {0, 0, 1}};
        tris_vis.store(0);
        const int CH = 256, blocos = (quantos + CH - 1) / CH;
        g.rodar(blocos, [&](int b) {
            long vis = 0;
            for (int i = b * CH; i < std::min(quantos, (b + 1) * CH); ++i) {
                ntri[i] = 0; ex0[i] = 1; ex1[i] = 0;
                float wx = px[cur][i] * esc, wy = py[cur][i] * (s / 1.5f), wz = pz[cur][i] * esc;
                float cvx[8], cvy[8], cvz[8], sx[8], sy[8];
                bool ok = true;
                float minx = 1e9f, maxx = -1e9f, miny = 1e9f, maxy = -1e9f;
                for (int c = 0; c < 8; ++c) {
                    float dx = wx + ((c & 1) ? s : -s) * 0.5f;
                    float dy = wy + ((c & 2) ? s : 0.0f) - camy;
                    float dz = wz + ((c & 4) ? s : -s) * 0.5f - camz;
                    cvx[c] = dx; cvy[c] = dy * cs + dz * sn; cvz[c] = -dy * sn + dz * cs;
                    if (cvz[c] < 0.5f) { ok = false; break; }
                    sx[c] = mx + foco * cvx[c] / cvz[c];
                    sy[c] = my - foco * cvy[c] / cvz[c];
                    minx = std::min(minx, sx[c]); maxx = std::max(maxx, sx[c]);
                    miny = std::min(miny, sy[c]); maxy = std::max(maxy, sy[c]);
                }
                if (!ok || maxx < 0 || minx >= W || maxy < 0 || miny >= H) continue;
                uint32_t h = h32(i * 7919u + 13);
                float cr = 0.3f + 0.7f * ((h & 255) / 255.0f), cg = 0.3f + 0.7f * (((h >> 8) & 255) / 255.0f), cb = 0.3f + 0.7f * (((h >> 16) & 255) / 255.0f);
                int slot = 0;
                for (int f = 0; f < 6; ++f) {
                    float nx = NRM[f][0], ny = NRM[f][1] * cs + NRM[f][2] * sn, nz = -NRM[f][1] * sn + NRM[f][2] * cs;
                    float fcx = 0, fcy = 0, fcz = 0;
                    for (int q = 0; q < 4; ++q) { int c = FACE[f][q]; fcx += cvx[c]; fcy += cvy[c]; fcz += cvz[c]; }
                    if (nx * fcx + ny * fcy + nz * fcz >= 0) continue;  // de costas para a camera
                    float lum = 0.3f + 0.7f * std::max(0.0f, NRM[f][0] * 0.4f + NRM[f][1] * 0.8f - NRM[f][2] * 0.45f);
                    uint32_t col = 0xFF000000u | ((uint32_t)std::min(255.0f, cb * lum * 255) << 16) | ((uint32_t)std::min(255.0f, cg * lum * 255) << 8) | (uint32_t)std::min(255.0f, cr * lum * 255);
                    static const int TRI[2][3] = {{0, 1, 2}, {0, 2, 3}};
                    for (int q = 0; q < 2; ++q) {
                        int a = FACE[f][TRI[q][0]], bb = FACE[f][TRI[q][1]], cc = FACE[f][TRI[q][2]];
                        float ax_ = sx[a], ay_ = sy[a], bx_ = sx[bb], by_ = sy[bb], cx_ = sx[cc], cy_ = sy[cc];
                        float area = (bx_ - ax_) * (cy_ - ay_) - (by_ - ay_) * (cx_ - ax_);
                        if (std::fabs(area) < 0.01f) continue;
                        if (area < 0) { std::swap(bx_, cx_); std::swap(by_, cy_); }
                        size_t id = (size_t)i * SLOTS + slot++;
                        x0[id] = ax_; y0[id] = ay_; x1[id] = bx_; y1[id] = by_; x2[id] = cx_; y2[id] = cy_;
                        tz[id] = (cvz[a] + cvz[bb] + cvz[cc]) * (1.0f / 3.0f);
                        tcor[id] = col;
                        bx0[id] = std::max(0, (int)std::floor(std::min({ax_, bx_, cx_})));
                        bx1[id] = std::min(W - 1, (int)std::ceil(std::max({ax_, bx_, cx_})));
                        by0[id] = std::max(0, (int)std::floor(std::min({ay_, by_, cy_})));
                        by1[id] = std::min(H - 1, (int)std::ceil(std::max({ay_, by_, cy_})));
                        ++vis;
                    }
                }
                ntri[i] = slot;
                if (slot > 0) {
                    ex0[i] = std::max(0, (int)std::floor(minx)); ex1[i] = std::min(W - 1, (int)std::ceil(maxx));
                    ey0[i] = std::max(0, (int)std::floor(miny)); ey1[i] = std::min(H - 1, (int)std::ceil(maxy));
                }
            }
            tris_vis += vis;
        });
    }

    void agrupar_em_blocos(int quantos) {
        auto sr0 = Clock::now();
        std::fill(tstart.begin(), tstart.end(), 0);
        for (int i = 0; i < quantos; ++i) {
            if (ntri[i] == 0) continue;
            for (int ty = ey0[i] / TILE; ty <= ey1[i] / TILE; ++ty)
                for (int tx = ex0[i] / TILE; tx <= ex1[i] / TILE; ++tx) ++tstart[ty * TX + tx + 1];
        }
        for (int q = 0; q < TX * TY; ++q) tstart[q + 1] += tstart[q];
        tlist.resize(tstart.back());
        for (int q = 0; q < TX * TY; ++q) tcur[q] = tstart[q];
        for (int i = 0; i < quantos; ++i) {
            if (ntri[i] == 0) continue;
            for (int ty = ey0[i] / TILE; ty <= ey1[i] / TILE; ++ty)
                for (int tx = ex0[i] / TILE; tx <= ex1[i] / TILE; ++tx) tlist[tcur[ty * TX + tx]++] = i;
        }
        serial_ms += ms_desde(sr0);
    }

    void pintar_bloco(int tile) {
        const int tx0 = (tile % TX) * TILE, ty0 = (tile / TX) * TILE;
        const int tx1 = std::min(tx0 + TILE, W) - 1, ty1 = std::min(ty0 + TILE, H) - 1;
        for (int y = ty0; y <= ty1; ++y)
            for (int x = tx0; x <= tx1; ++x) { cor[(size_t)y * W + x] = 0xFF2A1A10u; prof[(size_t)y * W + x] = 1e30f; }
        const int sombra = t.sombra;
        for (int q = tstart[tile]; q < tstart[tile + 1]; ++q) {
            int e = tlist[q];
            for (int sl = 0; sl < ntri[e]; ++sl) {
                size_t id = (size_t)e * SLOTS + sl;
                if (bx0[id] > tx1 || bx1[id] < tx0 || by0[id] > ty1 || by1[id] < ty0) continue;
                const float X[3] = {x0[id], x1[id], x2[id]}, Y[3] = {y0[id], y1[id], y2[id]};
                float A[3], B[3], C[3];
                for (int kk = 0; kk < 3; ++kk) {
                    int j = (kk + 1) % 3;
                    A[kk] = -(Y[j] - Y[kk]); B[kk] = (X[j] - X[kk]);
                    C[kk] = -(X[j] - X[kk]) * Y[kk] + (Y[j] - Y[kk]) * X[kk];
                }
                const float z = tz[id];
                const uint32_t col = tcor[id];
                const int cr = col & 255, cg = (col >> 8) & 255, cb = (col >> 16) & 255;
                const int ya = std::max(ty0, by0[id]), yb = std::min(ty1, by1[id]);
                for (int y = ya; y <= yb; ++y) {
                    const float py_ = y + 0.5f;
                    int xlo = std::max(tx0, bx0[id]), xhi = std::min(tx1, bx1[id]);
                    bool vazio = false;
                    for (int kk = 0; kk < 3; ++kk) {
                        float K = B[kk] * py_ + C[kk] + 0.5f * A[kk];
                        if (A[kk] > 0.0f) xlo = std::max(xlo, (int)std::ceil(-K / A[kk]));
                        else if (A[kk] < 0.0f) xhi = std::min(xhi, (int)std::floor(-K / A[kk]));
                        else if (K < 0.0f) vazio = true;
                    }
                    if (vazio || xlo > xhi) continue;
                    uint32_t* lc = &cor[(size_t)y * W];
                    float* lp = &prof[(size_t)y * W];
                    for (int x = xlo; x <= xhi; ++x) {
                        if (z < lp[x]) {
                            lp[x] = z;
                            float c = 0.5f + x * 0.0001f;  // iluminacao simulada: custo por pixel visivel
                            for (int s = 0; s < sombra; ++s) c = c * 0.97f + 0.03f * c * c + 0.001f;
                            int f = (int)(256.0f * (0.7f + 0.3f * std::min(1.0f, c)));
                            lc[x] = 0xFF000000u | ((uint32_t)((cb * f) >> 8) << 16) | ((uint32_t)((cg * f) >> 8) << 8) | (uint32_t)((cr * f) >> 8);
                        }
                    }
                }
            }
        }
    }

    // um quadro de desenho com 'quantos' objetos (0 = so o custo fixo: limpar a tela)
    void desenhar(Grupo& g, int quantos) {
        geometria(g, quantos);
        agrupar_em_blocos(quantos);
        g.rodar(TX * TY, [&](int tile) { pintar_bloco(tile); });
    }
};

// =====================================================================================
//  Medicoes
// =====================================================================================
struct ResA { double sim, ren, enc; size_t bytes; double tris, ser; };

static ResA medir_A(const Tipo& t, int W, int H, Grupo& g) {
    Cena c(t, W, H);
    double ts = 0, tr = 0; int q = 0;
    {   // primeiro quadro: aquecimento. Se a maquina for lenta, ele ja vale como amostra.
        auto a = Clock::now(); c.simular(g); double s1 = ms_desde(a);
        auto b = Clock::now(); c.desenhar(g, c.n); double r1 = ms_desde(b);
        if (s1 + r1 > 150.0) { ts = s1; tr = r1; q = 1; }
        else c.serial_ms = 0;
    }
    if (q == 0) {
        auto ini = Clock::now();
        while (q < 3 || (ms_desde(ini) < 220.0 && q < 40)) {
            auto a = Clock::now(); c.simular(g); ts += ms_desde(a);
            auto b = Clock::now(); c.desenhar(g, c.n); tr += ms_desde(b);
            ++q;
        }
    }
    ts /= q; tr /= q;
    const double ser = c.serial_ms / q;
    const bool lento = (ts + tr) > 150.0;
    const double vis = (double)c.tris_vis.load() * c.k;
#ifdef DEBUG_IMG
    { char nome[64]; std::snprintf(nome, sizeof nome, "dbg_%s_%d.ppm", t.nome, W); FILE* f = std::fopen(nome, "wb");
      std::fprintf(f, "P6\n%d %d\n255\n", W, H);
      for (size_t i = 0; i < (size_t)W * H; ++i) { uint32_t p = c.cor[i]; unsigned char rgb[3] = {(unsigned char)(p & 255), (unsigned char)((p >> 8) & 255), (unsigned char)((p >> 16) & 255)}; std::fwrite(rgb, 1, 3, f); }
      std::fclose(f); }
#endif
    // custo do JPEG (uma thread) no quadro desenhado
    jpg::Encoder enc(60);
    std::vector<uint8_t> out;
    double te = 0; const int reps = lento ? 1 : 3;
    for (int i = 0; i < reps; ++i) { auto a = Clock::now(); enc.encode(reinterpret_cast<const uint8_t*>(c.cor.data()), W, H, out); te += ms_desde(a); }
    // custo fixo (limpar a tela) nao cresce com a carga: so a parte variavel e extrapolada
    double fixo = 0; const int nf = lento ? 1 : 3;
    for (int i = 0; i < nf; ++i) { auto a = Clock::now(); c.desenhar(g, 0); fixo += ms_desde(a); }
    fixo /= nf;
    double ren_total = fixo + std::max(0.0, tr - fixo) * c.k;
    return {ts * c.k, ren_total, te / reps, out.size(), vis, ser * c.k};
}

// modo B: so simulacao + empacotar posicoes. devolve ms por quadro (ja extrapolado)
static double medir_B(const Tipo& t, Grupo& g) {
    Cena c(t, 64, 64);
    c.simular(g); c.empacotar(g);
    double tt = 0; int q = 0;
    auto ini = Clock::now();
    while (q < 3 || (ms_desde(ini) < 200.0 && q < 60)) {
        auto a = Clock::now(); c.simular(g); c.empacotar(g); tt += ms_desde(a); ++q;
    }
    return tt / q * c.k;
}

static double ler_meminfo_gb(const char* campo) {
    std::ifstream f("/proc/meminfo");
    std::string l;
    while (std::getline(f, l))
        if (l.rfind(campo, 0) == 0) return std::atof(l.c_str() + std::strlen(campo) + 1) / 1048576.0;
    return -1;
}

static const char* sel(double fps) { return fps >= 30.0 ? "[OK]" : "[NAO]"; }
static const char* ok3(bool tem, double fps) { return !tem ? "?" : (fps >= 30.0 ? "OK" : "nao"); }

#ifndef ORCAMENTO_MS
#define ORCAMENTO_MS 8000  // sites gratis cortam em ~13 s; o teste para sozinho antes
#endif

int main() {
    auto T0 = Clock::now();
    int HW = (int)std::max(1u, std::thread::hardware_concurrency());
    int N = std::min(HW, 4);  // como a Oracle gratis: 4 nucleos. Mais threads que CPU so atrapalha.
    double ram = ler_meminfo_gb("MemAvailable:");
    std::printf("SIMULADOR DE JOGOS NA NUVEM\n");
    std::printf("Nucleos: usando %d (de %d)", N, HW);
    if (ram > 0) std::printf(" | RAM livre: %.1f GB", ram);
    std::printf("\nCargas SINTETICAS (nao sao jogos\nreais). Meta: 30 FPS.\n");
    std::printf("Objetos: LEVE %d, MEDIO %d,\nPESADO %d, ULTRA %d\n", TIPOS[0].n_total, TIPOS[1].n_total, TIPOS[2].n_total, TIPOS[3].n_total);
    std::fflush(stdout);

    Grupo gN(N), g1(1);
    const int WA = 1280, HA = 720, WB = 640, HB = 352;
    ResA a720[4], a360[4], a1[4];
    double mb[4] = {0, 0, 0, 0};
    bool t720[4] = {}, t360[4] = {}, t1[4] = {}, tB[4] = {};
    auto sobra = [&] { return ORCAMENTO_MS - ms_desde(T0); };

    // ---- fase 1: modo B (rapido)
    std::printf("\n== B) servidor pensa,\n   celular desenha ==\n");
    for (int i = 0; i < 4; ++i) {
        if (sobra() < 400) { std::printf("%-7s sem tempo\n", TIPOS[i].nome); continue; }
        mb[i] = medir_B(TIPOS[i], gN); tB[i] = true;
        double fps = 1000.0 / mb[i], mbps = (double)TIPOS[i].n_total * 8 * 30 * 8 / 1e6;
        std::printf("%-7s %.0f FPS %s\n        rede %.1f Mbps %s\n", TIPOS[i].nome, fps, sel(fps), mbps, mbps <= 20.0 ? "[OK]" : "[PESADA]");
        std::fflush(stdout);
    }

    // ---- fase 2: modo A em 360p; fase 3: A em 360p com 1 nucleo; fase 4: A em 720p
    auto fase_A = [&](const char* titulo, int w, int h, Grupo& g, ResA* res, bool* tem, bool imprimir) {
        std::printf("\n%s\n", titulo);
        double ultimo = 0;
        bool parou = false;
        for (int i = 0; i < 4; ++i) {
            double previsto = (i == 0) ? 400.0 : ultimo * 3.0;
            if (parou || sobra() < previsto) { parou = true; if (imprimir) std::printf("%-7s sem tempo\n", TIPOS[i].nome); continue; }
            auto t0 = Clock::now();
            res[i] = medir_A(TIPOS[i], w, h, g); tem[i] = true;
            ultimo = ms_desde(t0);
            if (imprimir) {
                double fps = 1000.0 / (res[i].sim + res[i].ren + res[i].enc);
                std::printf("%-7s %.1f FPS %s\n   sim %.0f|des %.0f|jpeg %.0f ms\n", TIPOS[i].nome, fps, sel(fps), res[i].sim, res[i].ren, res[i].enc);
                std::fflush(stdout);
            }
        }
        if (!imprimir) std::printf("(medido)\n");
    };
    fase_A("== A) tudo no servidor + video\n   360p ==", WB, HB, gN, a360, t360, true);
    if (N > 1) fase_A("-- 360p com 1 nucleo (para estimar\n   o ganho de mais nucleos) --", WB, HB, g1, a1, t1, false);
    fase_A("== A) tudo no servidor + video\n   720p ==", WA, HA, gN, a720, t720, true);

    auto tot = [](const ResA& r) { return r.sim + r.ren + r.enc; };
    std::printf("\n=== RESUMO (30 FPS = OK) ===\n");
    std::printf("         A720  A360  B    Rede(B)\n");
    for (int i = 0; i < 4; ++i) {
        double mbps = (double)TIPOS[i].n_total * 8 * 30 * 8 / 1e6;
        std::printf("%-8s %-5s %-5s %-4s %s\n", TIPOS[i].nome,
                    ok3(t720[i], t720[i] ? 1000.0 / tot(a720[i]) : 0), ok3(t360[i], t360[i] ? 1000.0 / tot(a360[i]) : 0),
                    ok3(tB[i], tB[i] ? 1000.0 / mb[i] : 0), mbps <= 20.0 ? "OK" : "pesada");
    }

    std::printf("\n=== E COM MAIS NUCLEOS? (A, 360p) ===\n");
    if (N < 2) {
        std::printf("Rode numa maquina com 2+ nucleos\npara estimar o ganho.\n");
    } else {
        bool algum = false;
        for (int i = 0; i < 4; ++i) {
            if (!t360[i] || !t1[i]) continue;
            algum = true;
            double T1 = tot(a1[i]);
            double serie = std::min(T1, a1[i].ser + a1[i].enc);  // parte que nao divide (JPEG, agrupar, grade)
            double par = T1 - serie;
            auto fps = [&](double m) { return 1000.0 / (serie + par / m); };
            std::printf("%s: 1 nuc %.1f | %d nuc %.1f FPS\n", TIPOS[i].nome, 1000.0 / T1, N, 1000.0 / tot(a360[i]));
            std::printf("  estimativa 8 nuc: %.1f FPS\n  estimativa 16 nuc: %.1f FPS\n", fps(8), fps(16));
            if (fps(1e9) < 30.0) std::printf("  30 FPS: nao chega por este\n  caminho (JPEG/serie limita)\n");
            else if (fps(1) < 30.0) std::printf("  30 FPS pede ~%.0f nucleos\n", par / (33.3 - serie));
        }
        if (!algum) std::printf("Sem tempo para medir. Maquina lenta.\n");
        else std::printf("(estimativa otimista: a parte que\ndivide entre nucleos divide perfeito)\n");
    }
    std::printf("\nTempo total: %.1f s\n", ms_desde(T0) / 1000.0);
    std::printf("\nNOTAS\n- Cargas sinteticas: servem para comparar\n  maquinas e tipos de jogo, nao para\n  prever um jogo especifico.\n- PESADO e ULTRA rodam em parte da carga\n  e sao multiplicados (extrapolados).\n- JPEG roda em 1 thread; em cenas cheias\n  de detalhe custa e pesa mais na rede.\n- No modo B o celular desenha; o que a\n  GPU dele aguenta nao e medido aqui.\n- \"?\" = sem tempo para medir.\n");
    return 0;
}
