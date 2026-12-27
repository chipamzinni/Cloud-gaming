// medir_forca.cpp - cole no OneCompiler (ou no seu servidor) e execute.
// Mede a "forca" real da maquina em tres numeros:
//   1) GB de memoria RAM disponivel
//   2) GB/s de velocidade da memoria (o que mais limita jogo 3D em CPU)
//   3) GFLOPS de calculo (bilhoes de contas por segundo)
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

using Clock = std::chrono::steady_clock;

static double mem_gb(const char* campo) {  // le /proc/meminfo (Linux)
    std::ifstream f("/proc/meminfo");
    std::string linha;
    while (std::getline(f, linha))
        if (linha.rfind(campo, 0) == 0) return std::atof(linha.c_str() + std::strlen(campo) + 1) / 1048576.0;
    return -1;
}

// --- largura de banda: a[i] = b[i] + s*c[i] (le 2 arrays, escreve 1)
static void triad(size_t n, int repeticoes, double* segundos) {
    std::vector<float> a(n, 1.0f), b(n, 2.0f), c(n, 3.0f);
    auto t0 = Clock::now();
    for (int r = 0; r < repeticoes; ++r) {
        float s = 1.0f + r * 1e-6f;
        for (size_t i = 0; i < n; ++i) a[i] = b[i] + s * c[i];
        asm volatile("" ::: "memory");  // impede o compilador de pular o trabalho
    }
    *segundos = std::chrono::duration<double>(Clock::now() - t0).count();
    volatile float sink = a[n / 2]; (void)sink;
}

static double banda(int threads, size_t n, int rep) {
    std::vector<std::thread> v;
    std::vector<double> t(threads);
    for (int i = 0; i < threads; ++i) v.emplace_back(triad, n, rep, &t[i]);
    for (auto& x : v) x.join();
    double maior = *std::max_element(t.begin(), t.end());
    double bytes = 12.0 * n * rep * threads;  // 3 arrays x 4 bytes
    return bytes / maior / 1e9;  // GB/s
}

// --- calculo: multiplica e soma em 16 acumuladores independentes
static void conta(long it, float* out) {
    float a[16], b = 1.0000001f, c = 0.0000001f;
    for (int i = 0; i < 16; ++i) a[i] = 1.0f + i * 0.01f;
    for (long n = 0; n < it; ++n)
        for (int i = 0; i < 16; ++i) a[i] = a[i] * b + c;
    float s = 0;
    for (int i = 0; i < 16; ++i) s += a[i];
    *out = s;
}
static double gflops(int threads) {
    const long it = 40000000 / threads;
    std::vector<std::thread> v;
    std::vector<float> o(threads);
    auto t0 = Clock::now();
    for (int i = 0; i < threads; ++i) v.emplace_back(conta, it, &o[i]);
    for (auto& x : v) x.join();
    double s = std::chrono::duration<double>(Clock::now() - t0).count();
    return (double)it * threads * 32.0 / s / 1e9;  // 16 x (mul+soma) = 32 contas por volta
}

int main() {
    int nuc = (int)std::max(1u, std::thread::hardware_concurrency());
    double total = mem_gb("MemTotal:"), livre = mem_gb("MemAvailable:");
    std::printf("=== FORCA DA MAQUINA ===\n");
    std::printf("Nucleos: %d\n", nuc);
    if (total > 0) std::printf("RAM: %.1f GB no total, %.1f GB livres\n", total, livre);
    else std::printf("RAM: nao consegui ler (sistema sem /proc/meminfo)\n");

    // tamanho por thread: cabe em ~25%% da RAM livre, entre 8 MB e 128 MB por array
    double orcamento_gb = (livre > 0 ? livre : 2.0) * 0.25;
    size_t por_array = (size_t)(orcamento_gb * 1e9 / (12.0 * nuc));
    por_array = std::min<size_t>(std::max<size_t>(por_array, 2u << 20), 32u << 20);  // floats por array
    int rep = 6;
    std::printf("\nVelocidade da memoria (maior = melhor):\n");
    double b1 = banda(1, por_array, rep);
    double bn = banda(nuc, por_array, rep);
    std::printf("  1 nucleo : %6.1f GB/s\n", b1);
    std::printf("  %d nucleos: %6.1f GB/s\n", nuc, bn);

    std::printf("\nCalculo (maior = melhor):\n");
    double g1 = gflops(1), gn = gflops(nuc);
    std::printf("  1 nucleo : %6.1f GFLOPS\n", g1);
    std::printf("  %d nucleos: %6.1f GFLOPS\n", nuc, gn);

    std::printf("\n=== PARA COMPARAR (valores aproximados de placas de video) ===\n");
    std::printf("  GPU de entrada (GTX 1650):  ~128 GB/s e ~3000 GFLOPS\n");
    std::printf("  GPU media (RTX 3060):       ~360 GB/s e ~12700 GFLOPS\n");
    std::printf("Sua maquina: %.0f GB/s (%.0f%% da GPU de entrada) e %.0f GFLOPS (%.1f%%)\n", bn, bn / 128.0 * 100, gn, gn / 3000.0 * 100);
    std::printf("(o teste usa codigo simples, entao o pico real do chip e maior; serve de comparacao entre maquinas)\n");
    return 0;
}
