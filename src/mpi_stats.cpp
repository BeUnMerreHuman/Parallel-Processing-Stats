#include <mpi.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <limits>
#include <new>
#include <random>
#include <string>
#include <vector>

namespace {

constexpr int kPreviewLimit = 20;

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

void print_json_output(
    int n,
    int p,
    bool use_scatter,
    double seq_time_ms,
    double par_time_ms,
    double speedup,
    long long total,
    double average,
    int global_min,
    int global_max,
    const std::vector<int>& data,
    const std::vector<long long>& all_sums,
    const std::vector<int>& all_mins,
    const std::vector<int>& all_maxs
) {
    int base = n / p;
    int rem = n % p;

    std::cout << "{";
    std::cout << "\"n\":" << n << ",";
    std::cout << "\"p\":" << p << ",";
    std::cout << "\"mode\":\"" << (use_scatter ? "scatter" : "scatterv") << "\",";
    std::cout << std::fixed << std::setprecision(6);
    std::cout << "\"seq_time_ms\":" << seq_time_ms << ",";
    std::cout << "\"par_time_ms\":" << par_time_ms << ",";
    std::cout << std::setprecision(4);
    std::cout << "\"speedup\":" << speedup << ",";
    std::cout << "\"global\":{";
    std::cout << "\"total\":" << total << ",";
    std::cout << "\"average\":" << average << ",";
    std::cout << "\"min\":" << global_min << ",";
    std::cout << "\"max\":" << global_max;
    std::cout << "},";
    std::cout << "\"ranks\":[";

    int offset = 0;
    for (int r = 0; r < p; ++r) {
        int count = (r < rem) ? (base + 1) : base;
        int preview_len = std::min(count, kPreviewLimit);

        if (r > 0) {
            std::cout << ",";
        }
        std::cout << "{";
        std::cout << "\"rank\":" << r << ",";
        std::cout << "\"count\":" << count << ",";
        std::cout << "\"preview\":[";
        for (int i = 0; i < preview_len; ++i) {
            if (i > 0) {
                std::cout << ",";
            }
            std::cout << data[offset + i];
        }
        std::cout << "],";
        std::cout << "\"sum\":" << all_sums[r] << ",";
        if (count > 0) {
            std::cout << "\"min\":" << all_mins[r] << ",";
            std::cout << "\"max\":" << all_maxs[r];
        } else {
            std::cout << "\"min\":null,\"max\":null";
        }
        std::cout << "}";

        offset += count;
    }

    std::cout << "]}\n";
}

void print_text_output(
    int n,
    int p,
    bool use_scatter,
    double seq_time_ms,
    double par_time_ms,
    double speedup,
    long long total,
    double average,
    int global_min,
    int global_max,
    const std::vector<int>& data,
    const std::vector<long long>& all_sums,
    const std::vector<int>& all_mins,
    const std::vector<int>& all_maxs
) {
    int base = n / p;
    int rem = n % p;

    std::cout << "Distribution: " << (use_scatter ? "MPI_Scatter" : "MPI_Scatterv")
              << " (N=" << n << ", P=" << p << ")\n";

    int offset = 0;
    for (int r = 0; r < p; ++r) {
        int count = (r < rem) ? (base + 1) : base;
        int preview_len = std::min(count, kPreviewLimit);

        std::cout << "Process " << r << " got [";
        for (int i = 0; i < preview_len; ++i) {
            if (i > 0) {
                std::cout << ", ";
            }
            std::cout << data[offset + i];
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

        offset += count;
    }

    std::cout << "Total: " << total << "\n";
    std::cout << std::fixed << std::setprecision(2);
    std::cout << "Average: " << average << "\n";
    std::cout << "Min: " << global_min << "\n";
    std::cout << "Max: " << global_max << "\n";
    std::cout << std::setprecision(6);
    std::cout << "Sequential time: " << seq_time_ms << " ms\n";
    std::cout << "Parallel time: " << par_time_ms << " ms\n";
    std::cout << std::setprecision(4);
    std::cout << "Speedup: " << speedup << "x\n";
}

}  // namespace

int main(int argc, char* argv[]) {
    MPI_Init(&argc, &argv);

    int rank = 0;
    int size = 1;
    MPI_Comm_rank(MPI_COMM_WORLD, &rank);
    MPI_Comm_size(MPI_COMM_WORLD, &size);

    int status = 0;  // 0 = ok, 1 = error
    int n = 0;
    bool strict_mode = false;
    bool json_mode = false;
    std::vector<int> data;

    if (rank == 0) {
        bool has_n_arg = false;
        std::string n_arg;
        std::string err;

        for (int i = 1; i < argc; ++i) {
            std::string arg(argv[i]);
            if (arg == "--strict") {
                strict_mode = true;
            } else if (arg == "--json") {
                json_mode = true;
            } else if (arg == "--n") {
                if (i + 1 >= argc) {
                    err = "Error: --n requires an integer value.";
                    status = 1;
                    break;
                }
                has_n_arg = true;
                n_arg = argv[++i];
            } else {
                err = "Error: unknown argument '" + arg + "'.";
                status = 1;
                break;
            }
        }

        if (status == 0) {
            if (has_n_arg) {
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
            err = "Error: N (" + std::to_string(n) + ") is not evenly divisible by P (" +
                  std::to_string(size) + ") in --strict mode.";
            status = 1;
        }

        if (status == 0) {
            try {
                data.resize(static_cast<size_t>(n));
                std::random_device rd;
                std::mt19937 gen(rd());
                std::uniform_int_distribution<int> dist(1, 100);
                for (int i = 0; i < n; ++i) {
                    data[i] = dist(gen);
                }
            } catch (const std::bad_alloc&) {
                err = "Error: unable to allocate memory for N=" + std::to_string(n) + ".";
                status = 1;
            }
        }

        if (status != 0) {
            std::cerr << err << std::endl;
        }
    }

    // Broadcast validation/error status first so all ranks finalize cleanly on failure.
    MPI_Bcast(&status, 1, MPI_INT, 0, MPI_COMM_WORLD);
    if (status != 0) {
        MPI_Finalize();
        return 1;
    }

    // Broadcast dataset size N before distributing data.
    MPI_Bcast(&n, 1, MPI_INT, 0, MPI_COMM_WORLD);

    const bool use_scatter = (n % size == 0);
    const int base = n / size;
    const int rem = n % size;
    const int local_n = (rank < rem) ? (base + 1) : base;

    std::vector<int> sendcounts;
    std::vector<int> displs;
    if (rank == 0 && !use_scatter) {
        sendcounts.resize(static_cast<size_t>(size));
        displs.resize(static_cast<size_t>(size));
        int offset = 0;
        for (int r = 0; r < size; ++r) {
            sendcounts[r] = (r < rem) ? (base + 1) : base;
            displs[r] = offset;
            offset += sendcounts[r];
        }
    }

    std::vector<int> local_data(static_cast<size_t>(local_n));
    int dummy = 0;
    int* recv_buf = (local_n > 0) ? local_data.data() : &dummy;

    std::vector<long long> all_sums;
    std::vector<int> all_mins;
    std::vector<int> all_maxs;
    if (rank == 0) {
        all_sums.resize(static_cast<size_t>(size));
        all_mins.resize(static_cast<size_t>(size));
        all_maxs.resize(static_cast<size_t>(size));
    }

    // Synchronize all ranks immediately before timing parallel scatter, compute, and gather.
    MPI_Barrier(MPI_COMM_WORLD);
    double par_start = MPI_Wtime();

    if (use_scatter) {
        MPI_Scatter(
            rank == 0 ? data.data() : nullptr,
            base,
            MPI_INT,
            recv_buf,
            local_n,
            MPI_INT,
            0,
            MPI_COMM_WORLD
        );
    } else {
        MPI_Scatterv(
            rank == 0 ? data.data() : nullptr,
            rank == 0 ? sendcounts.data() : nullptr,
            rank == 0 ? displs.data() : nullptr,
            MPI_INT,
            recv_buf,
            local_n,
            MPI_INT,
            0,
            MPI_COMM_WORLD
        );
    }

    long long local_sum = 0;
    int local_min = 0;
    int local_max = 0;
    if (local_n > 0) {
        local_min = local_data[0];
        local_max = local_data[0];
        for (int i = 0; i < local_n; ++i) {
            int val = local_data[i];
            local_sum += val;
            if (val < local_min) {
                local_min = val;
            }
            if (val > local_max) {
                local_max = val;
            }
        }
    }

    MPI_Gather(
        &local_sum, 1, MPI_LONG_LONG,
        rank == 0 ? all_sums.data() : nullptr, 1, MPI_LONG_LONG,
        0, MPI_COMM_WORLD
    );
    MPI_Gather(
        &local_min, 1, MPI_INT,
        rank == 0 ? all_mins.data() : nullptr, 1, MPI_INT,
        0, MPI_COMM_WORLD
    );
    MPI_Gather(
        &local_max, 1, MPI_INT,
        rank == 0 ? all_maxs.data() : nullptr, 1, MPI_INT,
        0, MPI_COMM_WORLD
    );

    double par_end = MPI_Wtime();

    if (rank == 0) {
        long long total = 0;
        int global_min = 0;
        int global_max = 0;
        bool has_value = false;

        for (int r = 0; r < size; ++r) {
            int r_count = (r < rem) ? (base + 1) : base;
            if (r_count == 0) {
                continue;  // Skip empty ranks when N < P.
            }
            total += all_sums[r];
            if (!has_value) {
                global_min = all_mins[r];
                global_max = all_maxs[r];
                has_value = true;
            } else {
                if (all_mins[r] < global_min) {
                    global_min = all_mins[r];
                }
                if (all_maxs[r] > global_max) {
                    global_max = all_maxs[r];
                }
            }
        }

        double average = static_cast<double>(total) / static_cast<double>(n);

        // Plain sequential baseline over the exact same dataset on rank 0.
        double seq_start = MPI_Wtime();
        long long seq_sum = 0;
        int seq_min = data[0];
        int seq_max = data[0];
        for (int i = 0; i < n; ++i) {
            int val = data[i];
            seq_sum += val;
            if (val < seq_min) {
                seq_min = val;
            }
            if (val > seq_max) {
                seq_max = val;
            }
        }
        double seq_end = MPI_Wtime();

        // Cross-check sequential vs parallel results (also prevents -O2 dead-code elimination).
        if (seq_sum != total || seq_min != global_min || seq_max != global_max) {
            std::cerr << "Error: parallel and sequential statistics mismatch.\n";
            MPI_Finalize();
            return 1;
        }

        double seq_time = seq_end - seq_start;
        double par_time = par_end - par_start;
        double seq_time_ms = seq_time * 1000.0;
        double par_time_ms = par_time * 1000.0;
        double speedup = 0.0;
        if (par_time > 0.0) {
            double ratio = seq_time / par_time;
            if (std::isfinite(ratio)) {
                speedup = ratio;
            }
        }

        if (json_mode) {
            print_json_output(
                n, size, use_scatter, seq_time_ms, par_time_ms, speedup,
                total, average, global_min, global_max,
                data, all_sums, all_mins, all_maxs
            );
        } else {
            print_text_output(
                n, size, use_scatter, seq_time_ms, par_time_ms, speedup,
                total, average, global_min, global_max,
                data, all_sums, all_mins, all_maxs
            );
        }
        std::cout << std::flush;
    }

    MPI_Finalize();
    return 0;
}