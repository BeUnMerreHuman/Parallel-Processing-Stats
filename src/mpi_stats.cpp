#include <mpi.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <limits>
#include <new>
#include <random>
#include <string>
#include <vector>

namespace {

constexpr int kPreviewLimit = 20;
constexpr uint64_t kGamma = 0x9e3779b97f4a7c15ULL;

using Clock = std::chrono::steady_clock;

struct Stats {
    long long sum = 0;
    int min_val = 0;
    int max_val = 0;
};

double elapsed_ms(Clock::time_point start, Clock::time_point end) {
    return std::chrono::duration<double, std::milli>(end - start).count();
}

int value_at(uint64_t seed, uint64_t index) {
    uint64_t z = seed + (index + 1ULL) * kGamma;
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
    z = z ^ (z >> 31);
    return static_cast<int>(static_cast<uint32_t>(z >> 32) % 100u) + 1;
}

Stats compute_generated(uint64_t seed, uint64_t offset, int count, int* preview) {
    Stats s{};
    if (count <= 0) {
        return s;
    }

    int first = value_at(seed, offset);
    s.sum = first;
    s.min_val = first;
    s.max_val = first;
    if (preview) {
        preview[0] = first;
    }

    int p_len = std::min(count, kPreviewLimit);
    for (int i = 1; i < p_len; ++i) {
        int val = value_at(seed, offset + static_cast<uint64_t>(i));
        if (preview) {
            preview[i] = val;
        }
        s.sum += val;
        if (val < s.min_val) s.min_val = val;
        if (val > s.max_val) s.max_val = val;
    }

    for (int i = p_len; i < count; ++i) {
        int val = value_at(seed, offset + static_cast<uint64_t>(i));
        s.sum += val;
        if (val < s.min_val) s.min_val = val;
        if (val > s.max_val) s.max_val = val;
    }
    return s;
}

Stats scan_array(const int* data, int count) {
    Stats s{};
    if (count <= 0) {
        return s;
    }

    s.sum = data[0];
    s.min_val = data[0];
    s.max_val = data[0];
    for (int i = 1; i < count; ++i) {
        int val = data[i];
        s.sum += val;
        if (val < s.min_val) s.min_val = val;
        if (val > s.max_val) s.max_val = val;
    }
    return s;
}

bool parse_positive_int(const std::string& s, int& out) {
    if (s.empty()) {
        return false;
    }
    size_t start = (s[0] == '+') ? 1 : 0;
    if (start == s.size()) {
        return false;
    }
    for (size_t i = start; i < s.size(); ++i) {
        if (!std::isdigit(static_cast<unsigned char>(s[i]))) {
            return false;
        }
    }
    try {
        long long val = std::stoll(s);
        if (val < 1 || val > std::numeric_limits<int>::max()) {
            return false;
        }
        out = static_cast<int>(val);
        return true;
    } catch (...) {
        return false;
    }
}

void print_json(
    int n,
    int p,
    const char* mode,
    double seq_ms,
    double par_ms,
    double speedup,
    long long total,
    double average,
    int global_min,
    int global_max,
    const std::vector<long long>& all_sums,
    const std::vector<int>& all_mins,
    const std::vector<int>& all_maxs,
    const std::vector<int>& all_previews
) {
    int base = n / p;
    int rem = n % p;

    std::cout << "{\"n\":" << n << ",\"p\":" << p << ",\"mode\":\"" << mode << "\",";
    std::cout << std::fixed << std::setprecision(6);
    std::cout << "\"seq_time_ms\":" << seq_ms << ",\"par_time_ms\":" << par_ms << ",";
    std::cout << std::setprecision(4) << "\"speedup\":" << speedup << ",";
    std::cout << "\"global\":{\"total\":" << total << ",\"average\":" << average
              << ",\"min\":" << global_min << ",\"max\":" << global_max << "},\"ranks\":[";

    for (int r = 0; r < p; ++r) {
        int count = (r < rem) ? (base + 1) : base;
        int p_len = std::min(count, kPreviewLimit);
        int p_off = r * kPreviewLimit;

        if (r > 0) std::cout << ",";
        std::cout << "{\"rank\":" << r << ",\"count\":" << count << ",\"preview\":[";
        for (int i = 0; i < p_len; ++i) {
            if (i > 0) std::cout << ",";
            std::cout << all_previews[p_off + i];
        }
        std::cout << "],\"sum\":" << all_sums[r];
        if (count > 0) {
            std::cout << ",\"min\":" << all_mins[r] << ",\"max\":" << all_maxs[r] << "}";
        } else {
            std::cout << ",\"min\":null,\"max\":null}";
        }
    }
    std::cout << "]}\n";
}

void print_text(
    int n,
    int p,
    bool scatter_mode,
    const char* mode,
    double seq_ms,
    double par_ms,
    double scatter_ms,
    double compute_ms,
    double gather_ms,
    double speedup,
    long long total,
    double average,
    int global_min,
    int global_max,
    const std::vector<long long>& all_sums,
    const std::vector<int>& all_mins,
    const std::vector<int>& all_maxs,
    const std::vector<int>& all_previews
) {
    int base = n / p;
    int rem = n % p;

    std::cout << "Distribution: " << mode << " (N=" << n << ", P=" << p << ")\n";
    for (int r = 0; r < p; ++r) {
        int count = (r < rem) ? (base + 1) : base;
        int p_len = std::min(count, kPreviewLimit);
        int p_off = r * kPreviewLimit;

        std::cout << "Process " << r << " got [";
        for (int i = 0; i < p_len; ++i) {
            if (i > 0) std::cout << ", ";
            std::cout << all_previews[p_off + i];
        }
        if (count > kPreviewLimit) {
            std::cout << ", ... (" << count << " total)";
        }
        std::cout << "] sum=" << all_sums[r];
        if (count > 0) {
            std::cout << " min=" << all_mins[r] << " max=" << all_maxs[r] << "\n";
        } else {
            std::cout << " min=N/A max=N/A\n";
        }
    }

    std::cout << "Total: " << total << "\n";
    std::cout << std::fixed << std::setprecision(2) << "Average: " << average << "\n";
    std::cout << "Min: " << global_min << "\nMax: " << global_max << "\n";
    std::cout << std::setprecision(6);
    if (scatter_mode) {
        std::cout << "Scatter time: " << scatter_ms << " ms\n";
        std::cout << "Compute time (max rank): " << compute_ms << " ms\n";
        std::cout << "Gather time: " << gather_ms << " ms\n";
    }
    std::cout << "Sequential time: " << seq_ms << " ms\n";
    std::cout << "Parallel time: " << par_ms << " ms\n";
    std::cout << std::setprecision(4) << "Speedup: " << speedup << "x\n";
}

} 

int main(int argc, char* argv[]) {
    MPI_Init(&argc, &argv);

    int rank = 0;
    int size = 1;
    MPI_Comm_rank(MPI_COMM_WORLD, &rank);
    MPI_Comm_size(MPI_COMM_WORLD, &size);

    int status = 0;
    int n = 0;
    bool strict_mode = false;
    bool json_mode = false;
    bool scatter_mode = false;
    uint64_t seed = 0;

    if (rank == 0) {
        bool has_n = false;
        std::string n_arg;
        std::string err;

        for (int i = 1; i < argc; ++i) {
            std::string arg(argv[i]);
            if (arg == "--strict") {
                strict_mode = true;
            } else if (arg == "--json") {
                json_mode = true;
            } else if (arg == "--scatter") {
                scatter_mode = true;
            } else if (arg == "--n") {
                if (i + 1 >= argc) {
                    err = "Error: --n requires an integer value.";
                    status = 1;
                    break;
                }
                has_n = true;
                n_arg = argv[++i];
            } else {
                err = "Error: unknown argument '" + arg + "'.";
                status = 1;
                break;
            }
        }

        if (status == 0) {
            if (has_n) {
                if (!parse_positive_int(n_arg, n)) {
                    err = "Error: N must be an integer >= 1 (and <= INT_MAX).";
                    status = 1;
                }
            } else {
                std::string token;
                if (!(std::cin >> token) || !parse_positive_int(token, n)) {
                    err = "Error: failed to read valid integer N >= 1 from stdin.";
                    status = 1;
                }
            }
        }

        if (status == 0 && strict_mode && (n % size != 0)) {
            err = "Error: N (" + std::to_string(n) + ") is not divisible by P (" +
                  std::to_string(size) + ") in --strict mode.";
            status = 1;
        }

        if (status == 0) {
            std::random_device rd;
            seed = (static_cast<uint64_t>(rd()) << 32) ^ static_cast<uint64_t>(rd());
        } else {
            std::cerr << err << "\n";
        }
    }

    MPI_Bcast(&status, 1, MPI_INT, 0, MPI_COMM_WORLD);
    if (status != 0) {
        MPI_Finalize();
        return 1;
    }

    int meta[2] = {n, scatter_mode ? 1 : 0};
    MPI_Bcast(meta, 2, MPI_INT, 0, MPI_COMM_WORLD);
    MPI_Bcast(&seed, 1, MPI_UINT64_T, 0, MPI_COMM_WORLD);
    n = meta[0];
    scatter_mode = (meta[1] != 0);

    const int base = n / size;
    const int rem = n % size;
    const int local_n = (rank < rem) ? (base + 1) : base;
    const uint64_t offset =
        static_cast<uint64_t>(rank) * static_cast<uint64_t>(base) +
        static_cast<uint64_t>(std::min(rank, rem));
    const bool even = (rem == 0);

    std::vector<int> data;
    std::vector<int> local_data;
    std::vector<int> sendcounts;
    std::vector<int> displs;
    int dummy = 0;

    if (scatter_mode) {
        int alloc_fail = 0;
        try {
            if (rank == 0) {
                data.resize(static_cast<size_t>(n));
                if (!even) {
                    sendcounts.resize(static_cast<size_t>(size));
                    displs.resize(static_cast<size_t>(size));
                    int cur = 0;
                    for (int r = 0; r < size; ++r) {
                        sendcounts[r] = (r < rem) ? (base + 1) : base;
                        displs[r] = cur;
                        cur += sendcounts[r];
                    }
                }
            } else {
                local_data.resize(static_cast<size_t>(local_n));
            }
        } catch (const std::bad_alloc&) {
            alloc_fail = 1;
        }

        int any_fail = 0;
        MPI_Allreduce(&alloc_fail, &any_fail, 1, MPI_INT, MPI_MAX, MPI_COMM_WORLD);
        if (any_fail) {
            if (rank == 0) {
                std::cerr << "Error: out of memory in --scatter mode for N=" << n
                          << ". Omit --scatter to use distributed mode.\n";
            }
            MPI_Finalize();
            return 1;
        }

        if (rank == 0) {
            for (int i = 0; i < n; ++i) {
                data[i] = value_at(seed, static_cast<uint64_t>(i));
            }
        }
    }

    int local_preview[kPreviewLimit] = {};
    Stats local_stats{};

    std::vector<long long> all_sums(rank == 0 ? static_cast<size_t>(size) : 0);
    std::vector<int> all_mins(rank == 0 ? static_cast<size_t>(size) : 0);
    std::vector<int> all_maxs(rank == 0 ? static_cast<size_t>(size) : 0);
    std::vector<int> all_previews(rank == 0 ? static_cast<size_t>(size) * kPreviewLimit : 0);

    double par_ms = 0.0;
    double scatter_ms = 0.0;
    double compute_ms = 0.0;
    double gather_ms = 0.0;

    MPI_Barrier(MPI_COMM_WORLD);
    const Clock::time_point par_start = Clock::now();

    if (!scatter_mode) {
        local_stats = compute_generated(seed, offset, local_n, local_preview);
    } else {
        int* recv_ptr = (local_n > 0) ? local_data.data() : &dummy;
        const Clock::time_point sc0 = Clock::now();
        if (even) {
            if (rank == 0) {
                MPI_Scatter(data.data(), base, MPI_INT, MPI_IN_PLACE, 0, MPI_INT, 0, MPI_COMM_WORLD);
            } else {
                MPI_Scatter(nullptr, 0, MPI_INT, recv_ptr, local_n, MPI_INT, 0, MPI_COMM_WORLD);
            }
        } else {
            if (rank == 0) {
                MPI_Scatterv(data.data(), sendcounts.data(), displs.data(), MPI_INT,
                             MPI_IN_PLACE, 0, MPI_INT, 0, MPI_COMM_WORLD);
            } else {
                MPI_Scatterv(nullptr, nullptr, nullptr, MPI_INT,
                             recv_ptr, local_n, MPI_INT, 0, MPI_COMM_WORLD);
            }
        }
        const Clock::time_point sc1 = Clock::now();
        if (rank == 0) {
            scatter_ms = elapsed_ms(sc0, sc1);
        }

        const int* slice = (rank == 0) ? data.data() : local_data.data();
        int p_len = std::min(local_n, kPreviewLimit);
        for (int i = 0; i < p_len; ++i) {
            local_preview[i] = slice[i];
        }

        const Clock::time_point c0 = Clock::now();
        local_stats = scan_array(slice, local_n);
        double local_compute_ms = elapsed_ms(c0, Clock::now());
        MPI_Reduce(&local_compute_ms, &compute_ms, 1, MPI_DOUBLE, MPI_MAX, 0, MPI_COMM_WORLD);
    }

    const Clock::time_point g0 = Clock::now();
    MPI_Gather(&local_stats.sum, 1, MPI_LONG_LONG,
               rank == 0 ? all_sums.data() : nullptr, 1, MPI_LONG_LONG, 0, MPI_COMM_WORLD);
    MPI_Gather(&local_stats.min_val, 1, MPI_INT,
               rank == 0 ? all_mins.data() : nullptr, 1, MPI_INT, 0, MPI_COMM_WORLD);
    MPI_Gather(&local_stats.max_val, 1, MPI_INT,
               rank == 0 ? all_maxs.data() : nullptr, 1, MPI_INT, 0, MPI_COMM_WORLD);
    MPI_Gather(local_preview, kPreviewLimit, MPI_INT,
               rank == 0 ? all_previews.data() : nullptr, kPreviewLimit, MPI_INT, 0, MPI_COMM_WORLD);
    const Clock::time_point par_end = Clock::now();

    if (rank == 0) {
        gather_ms = elapsed_ms(g0, par_end);
        par_ms = elapsed_ms(par_start, par_end);
    }

    MPI_Finalize();
    if (rank != 0) {
        return 0;
    }

    long long total = 0;
    int global_min = 0;
    int global_max = 0;
    bool has_value = false;
    for (int r = 0; r < size; ++r) {
        int r_count = (r < rem) ? (base + 1) : base;
        if (r_count == 0) continue;
        total += all_sums[r];
        if (!has_value) {
            global_min = all_mins[r];
            global_max = all_maxs[r];
            has_value = true;
        } else {
            if (all_mins[r] < global_min) global_min = all_mins[r];
            if (all_maxs[r] > global_max) global_max = all_maxs[r];
        }
    }

    const Clock::time_point s0 = Clock::now();
    Stats seq = scatter_mode
        ? scan_array(data.data(), n)
        : compute_generated(seed, 0, n, nullptr);
    const double seq_ms = elapsed_ms(s0, Clock::now());

    if (seq.sum != total || seq.min_val != global_min || seq.max_val != global_max) {
        std::cerr << "Error: parallel and sequential statistics mismatch.\n";
        return 1;
    }

    double average = static_cast<double>(total) / static_cast<double>(n);
    double speedup = (par_ms > 0.0 && std::isfinite(seq_ms / par_ms)) ? (seq_ms / par_ms) : 0.0;
    const char* mode = scatter_mode ? (even ? "scatter" : "scatterv") : "distributed";

    if (json_mode) {
        print_json(n, size, mode, seq_ms, par_ms, speedup, total, average,
                   global_min, global_max, all_sums, all_mins, all_maxs, all_previews);
    } else {
        print_text(n, size, scatter_mode, mode, seq_ms, par_ms, scatter_ms, compute_ms,
                   gather_ms, speedup, total, average, global_min, global_max,
                   all_sums, all_mins, all_maxs, all_previews);
    }
    return 0;
}