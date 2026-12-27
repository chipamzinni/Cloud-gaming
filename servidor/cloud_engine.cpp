// cloud_engine.cpp
// Motor 3D por CPU pura (sem GPU) para o projeto de cloud gaming custo zero.
//
// O que ele aplica da conversa:
//  - CPU affinity: cada thread fica fixa num núcleo físico (sem briga entre elas)
//  - Renderização por tiles: a tela é dividida em blocos 64x64, cada núcleo pega um bloco
//  - Data-Oriented Design: triângulos em arrays separados (SoA), leitura contínua em cache
//  - Memory pooling: toda a memória é alocada UMA vez no início, nada de malloc por quadro
//  - Huge pages: pedido ao kernel para reduzir buscas de endereço na RAM
//  - Sem if/else dentro do laço de pixels: depth test com seleção (o compilador vetoriza em
//    SSE/AVX no x86 e NEON no ARM)
//  - Saída raw RGBA em stdout para enviar a um encoder (ffmpeg / Sunshine) no streaming
//
// Compilar (x86):   g++ -O3 -march=native -std=c++17 -pthread cloud_engine.cpp -o cloud_engine
// Compilar (ARM):   g++ -O3 -mcpu=native  -std=c++17 -pthread cloud_engine.cpp -o cloud_engine
//
// Usar:  ./cloud_engine [threads] [quadros] [cubos] [raw]
//   ./cloud_engine 4 300 400          -> benchmark, mostra FPS e salva frame.ppm
//   ./cloud_engine 4 600 400 raw | ffmpeg -f rawvideo -pixel_format rgba -video_size 1280x720
//        -framerate 30 -i - -c:v libx264 -preset ultrafast -tune zerolatency saida.mp4

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <thread>
#include <vector>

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
constexpr int TRIS_PER_CUBE = 12;   // 6 faces x 2 triângulos (espaço reservado por cubo)
constexpr int CUBES_PER_CHUNK = 16;
constexpr uint32_t BG_COLOR = 0xFF2A1A10;  // ABGR (R=0x10, G=0x1A, B=0x2A)

// ---------------------------------------------------------------- memória (pool)
static void* pool_alloc(size_t bytes) {
    const size_t align = 2u * 1024 * 1024;  // 2 MB = tamanho de huge page
    size_t size = (bytes + align - 1) / align * align;
    void* p = std::aligned_alloc(align, size);
    if (!p) { std::fprintf(stderr, "sem memoria\n"); std::exit(1); }
#ifdef MADV_HUGEPAGE
    madvise(p, size, MADV_HUGEPAGE);  // melhor esforço; se falhar, segue normal
#endif
    std::memset(p, 0, size);
    return p;
}

// ---------------------------------------------------------------- cena em SoA
struct TriBuffer {
    // um array por campo (Structure of Arrays) -> leitura sequencial no cache
    float *x0, *y0, *x1, *y1, *x2, *y2, *z;
    int *minx, *maxx, *miny, *maxy;  // caixa delimitadora (minx>maxx = triângulo inválido)
    uint32_t* color;
    int capacity = 0;

    void init(int n) {
        capacity = n;
        auto f = [&]() { return static_cast<float*>(pool_alloc(sizeof(float) * n)); };
        auto i = [&]() { return static_cast<int*>(pool_alloc(sizeof(int) * n)); };
        x0 = f(); y0 = f(); x1 = f(); y1 = f(); x2 = f(); y2 = f(); z = f();
        minx = i(); maxx = i(); miny = i(); maxy = i();
        color = static_cast<uint32_t*>(pool_alloc(sizeof(uint32_t) * n));
        for (int k = 0; k < n; ++k) { minx[k] = 1; maxx[k] = 0; miny[k] = 1; maxy[k] = 0; }
    }
};

struct Engine {
    int threads = 1;
    int cubes = 100;
    int frames = 100;
    bool raw = false;

    TriBuffer tris;
    uint32_t* color_buf = nullptr;  // framebuffer RGBA
    float* depth_buf = nullptr;

    std::atomic<int> chunk_counter{0};
    std::atomic<int> tile_counter{0};
    int num_chunks = 0;
    int cols = 1;
    float cam_dist = 10.0f;
    float angle = 0.0f;
    int frame_index = 0;
};

// ---------------------------------------------------------------- matemática simples
struct V3 { float x, y, z; };

static inline V3 rotate(V3 v, float ay, float ax) {
    float cy = std::cos(ay), sy = std::sin(ay);
    float x1 = v.x * cy + v.z * sy;
    float z1 = -v.x * sy + v.z * cy;
    float cx = std::cos(ax), sx = std::sin(ax);
    float y2 = v.y * cx - z1 * sx;
    float z2 = v.y * sx + z1 * cx;
    return {x1, y2, z2};
}

static inline uint32_t shade(int cube, float light) {
    // cor base por cubo (varia com o índice), multiplicada pela luz
    float r = 0.35f + 0.65f * (0.5f + 0.5f * std::sin(cube * 0.37f));
    float g = 0.35f + 0.65f * (0.5f + 0.5f * std::sin(cube * 0.37f + 2.1f));
    float b = 0.35f + 0.65f * (0.5f + 0.5f * std::sin(cube * 0.37f + 4.2f));
    auto c = [&](float v) { return (uint32_t)std::min(255.0f, std::max(0.0f, v * light * 255.0f)); };
    return 0xFF000000u | (c(b) << 16) | (c(g) << 8) | c(r);
}

// ---------------------------------------------------------------- fase A: geometria
static void transform_chunk(Engine& e, int chunk) {
    const float focal = 900.0f;
    const float cx = W * 0.5f, cy = H * 0.5f;
    const V3 light = {0.4f, 0.7f, -0.6f};  // direção da luz (já ~normalizada)
    const float spacing = 1.7f;

    int c0 = chunk * CUBES_PER_CHUNK;
    int c1 = std::min(c0 + CUBES_PER_CHUNK, e.cubes);
    for (int c = c0; c < c1; ++c) {
        TriBuffer& t = e.tris;
        int base = c * TRIS_PER_CUBE;
        for (int k = 0; k < TRIS_PER_CUBE; ++k) { t.minx[base + k] = 1; t.maxx[base + k] = 0; }

        int gx = c % e.cols, gy = c / e.cols;
        V3 center = {(gx - e.cols * 0.5f) * spacing, (gy - e.cols * 0.5f) * spacing, 0.0f};
        float ay = e.angle + c * 0.13f;
        float ax = e.angle * 0.6f + c * 0.07f;

        int slot = 0;
        for (int axis = 0; axis < 3; ++axis) {
            for (int sgn = -1; sgn <= 1; sgn += 2) {
                V3 n = {0, 0, 0};
                (&n.x)[axis] = (float)sgn;
                V3 nr = rotate(n, ay, ax);

                int b = (axis + 1) % 3, cc = (axis + 2) % 3;
                static const int sb[4] = {-1, 1, 1, -1};
                static const int sc[4] = {-1, -1, 1, 1};
                V3 p[4];
                V3 face_center_cam = {0, 0, 0};
                for (int i = 0; i < 4; ++i) {
                    V3 l = {0, 0, 0};
                    (&l.x)[axis] = 0.5f * sgn;
                    (&l.x)[b] = 0.5f * sb[i];
                    (&l.x)[cc] = 0.5f * sc[i];
                    V3 r = rotate(l, ay, ax);
                    p[i] = {r.x + center.x, r.y + center.y, r.z + center.z + e.cam_dist};
                    face_center_cam.x += p[i].x * 0.25f;
                    face_center_cam.y += p[i].y * 0.25f;
                    face_center_cam.z += p[i].z * 0.25f;
                }
                // backface culling: normal apontando para longe da câmera (que está na origem)
                float facing = nr.x * face_center_cam.x + nr.y * face_center_cam.y + nr.z * face_center_cam.z;
                if (facing >= 0.0f) continue;
                if (p[0].z < 0.5f || p[1].z < 0.5f || p[2].z < 0.5f || p[3].z < 0.5f) continue;

                float lum = nr.x * light.x + nr.y * light.y + nr.z * light.z;
                lum = std::max(0.0f, -lum) * 0.8f + 0.2f;
                uint32_t col = shade(c, lum);

                float sxp[4], syp[4];
                for (int i = 0; i < 4; ++i) {
                    float inv = focal / p[i].z;
                    sxp[i] = cx + p[i].x * inv;
                    syp[i] = cy - p[i].y * inv;
                }
                static const int idx[2][3] = {{0, 1, 2}, {0, 2, 3}};
                for (int q = 0; q < 2; ++q) {
                    int i0 = idx[q][0], i1 = idx[q][1], i2 = idx[q][2];
                    float ax_ = sxp[i0], ay_ = syp[i0];
                    float bx_ = sxp[i1], by_ = syp[i1];
                    float cx_ = sxp[i2], cy_ = syp[i2];
                    float area = (bx_ - ax_) * (cy_ - ay_) - (by_ - ay_) * (cx_ - ax_);
                    if (std::fabs(area) < 0.01f) continue;
                    if (area < 0.0f) { std::swap(bx_, cx_); std::swap(by_, cy_); }  // garante área > 0

                    int s = base + slot++;
                    t.x0[s] = ax_; t.y0[s] = ay_;
                    t.x1[s] = bx_; t.y1[s] = by_;
                    t.x2[s] = cx_; t.y2[s] = cy_;
                    t.z[s] = (p[i0].z + p[i1].z + p[i2].z) * (1.0f / 3.0f);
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

// ---------------------------------------------------------------- fase B: pixels
static void render_tile(Engine& e, int tile) {
    const int tx0 = (tile % TILES_X) * TILE;
    const int ty0 = (tile / TILES_X) * TILE;
    const int tx1 = std::min(tx0 + TILE, W) - 1;  // inclusivo
    const int ty1 = std::min(ty0 + TILE, H) - 1;

    // limpa só o próprio tile (nenhuma outra thread mexe nele)
    for (int y = ty0; y <= ty1; ++y) {
        uint32_t* crow = e.color_buf + (size_t)y * W;
        float* drow = e.depth_buf + (size_t)y * W;
        for (int x = tx0; x <= tx1; ++x) { crow[x] = BG_COLOR; drow[x] = 1e30f; }
    }

    const TriBuffer& t = e.tris;
    const int n = e.cubes * TRIS_PER_CUBE;
    for (int i = 0; i < n; ++i) {
        // rejeição rápida pela caixa delimitadora
        if (t.minx[i] > tx1 || t.maxx[i] < tx0 || t.miny[i] > ty1 || t.maxy[i] < ty0) continue;

        const float X[3] = {t.x0[i], t.x1[i], t.x2[i]};
        const float Y[3] = {t.y0[i], t.y1[i], t.y2[i]};
        // função de aresta E(x,y) = A*x + B*y + C  (>= 0 dentro do triângulo)
        float A[3], B[3], C[3];
        for (int k = 0; k < 3; ++k) {
            int j = (k + 1) % 3;
            A[k] = -(Y[j] - Y[k]);
            B[k] = (X[j] - X[k]);
            C[k] = -(X[j] - X[k]) * Y[k] + (Y[j] - Y[k]) * X[k];
        }
        const float z = t.z[i];
        const uint32_t col = t.color[i];

        const int ya = std::max(ty0, t.miny[i]);
        const int yb = std::min(ty1, t.maxy[i]);
        for (int y = ya; y <= yb; ++y) {
            const float py = y + 0.5f;
            int xlo = std::max(tx0, t.minx[i]);
            int xhi = std::min(tx1, t.maxx[i]);
            bool empty = false;
            for (int k = 0; k < 3; ++k) {
                float K = B[k] * py + C[k] + 0.5f * A[k];  // E = A*x + K
                if (A[k] > 0.0f) {
                    xlo = std::max(xlo, (int)std::ceil(-K / A[k]));
                } else if (A[k] < 0.0f) {
                    xhi = std::min(xhi, (int)std::floor(-K / A[k]));
                } else if (K < 0.0f) {
                    empty = true;
                }
            }
            if (empty || xlo > xhi) continue;

            uint32_t* crow = e.color_buf + (size_t)y * W;
            float* drow = e.depth_buf + (size_t)y * W;
            // laço sem desvios: o compilador transforma em instruções vetoriais
            for (int x = xlo; x <= xhi; ++x) {
                float d = drow[x];
                bool m = z < d;
                drow[x] = m ? z : d;
                crow[x] = m ? col : crow[x];
            }
        }
    }
}

// ---------------------------------------------------------------- threads e afinidade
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

// chamado por UMA thread cada vez que todas chegam na barreira
struct PhaseDone {
    Engine* e;
    int phase = 0;
    void operator()() noexcept {
        e->chunk_counter.store(0);
        e->tile_counter.store(0);
        if (++phase % 2 == 0) {  // fim da fase de pixels = quadro completo
            if (e->raw) std::fwrite(e->color_buf, sizeof(uint32_t), (size_t)W * H, stdout);
            e->frame_index++;
            e->angle = e->frame_index * 0.02f;
        }
    }
};
// barreira própria (o std::barrier só existe no C++20; assim compila em C++17 também)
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
            done();  // a última thread a chegar executa a função de fim de fase
            ++generation;
            cv.notify_all();
        } else {
            cv.wait(lk, [&] { return g != generation; });
        }
    }
};

static void worker(Engine& e, FrameBarrier& bar, int id) {
    pin_to_core(id);
    for (int f = 0; f < e.frames; ++f) {
        int c;
        while ((c = e.chunk_counter.fetch_add(1)) < e.num_chunks) transform_chunk(e, c);
        bar.arrive_and_wait();  // todos terminaram a geometria
        int t;
        while ((t = e.tile_counter.fetch_add(1)) < NUM_TILES) render_tile(e, t);
        bar.arrive_and_wait();  // todos terminaram os pixels -> quadro pronto
    }
}

static void write_ppm(const Engine& e, const char* path) {
    FILE* f = std::fopen(path, "wb");
    if (!f) return;
    std::fprintf(f, "P6\n%d %d\n255\n", W, H);
    std::vector<unsigned char> row(W * 3);
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            uint32_t p = e.color_buf[(size_t)y * W + x];
            row[x * 3 + 0] = p & 0xFF;
            row[x * 3 + 1] = (p >> 8) & 0xFF;
            row[x * 3 + 2] = (p >> 16) & 0xFF;
        }
        std::fwrite(row.data(), 1, row.size(), f);
    }
    std::fclose(f);
}

int main(int argc, char** argv) {
    Engine e;
    e.threads = argc > 1 ? std::max(1, std::atoi(argv[1])) : (int)std::max(1u, std::thread::hardware_concurrency());
    e.frames = argc > 2 ? std::max(1, std::atoi(argv[2])) : 120;
    e.cubes = argc > 3 ? std::max(1, std::atoi(argv[3])) : 400;
    e.raw = argc > 4 && std::strcmp(argv[4], "raw") == 0;

    e.cols = (int)std::ceil(std::sqrt((double)e.cubes));
    e.cam_dist = std::max(10.0f, e.cols * 1.9f);
    e.num_chunks = (e.cubes + CUBES_PER_CHUNK - 1) / CUBES_PER_CHUNK;

    // pool: tudo alocado agora, nada alocado durante o jogo
    e.tris.init(e.cubes * TRIS_PER_CUBE);
    e.color_buf = static_cast<uint32_t*>(pool_alloc(sizeof(uint32_t) * W * H));
    e.depth_buf = static_cast<float*>(pool_alloc(sizeof(float) * W * H));

    FrameBarrier bar(e.threads, PhaseDone{&e});

    std::fprintf(stderr, "Motor CPU: %dx%d | %d threads | %d cubos | %d quadros\n", W, H, e.threads, e.cubes, e.frames);

    auto t0 = std::chrono::steady_clock::now();
    std::vector<std::thread> pool;
    for (int i = 1; i < e.threads; ++i) pool.emplace_back(worker, std::ref(e), std::ref(bar), i);
    worker(e, bar, 0);
    for (auto& th : pool) th.join();
    auto t1 = std::chrono::steady_clock::now();

    double secs = std::chrono::duration<double>(t1 - t0).count();
    std::fprintf(stderr, "Tempo: %.2f s | FPS medio: %.1f | %.2f ms/quadro\n", secs, e.frames / secs, secs * 1000.0 / e.frames);
    if (!e.raw) {
        write_ppm(e, "frame.ppm");
        std::fprintf(stderr, "Ultimo quadro salvo em frame.ppm\n");
    }
    return 0;
}
