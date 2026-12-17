#include "httplib.h"
#include "json.hpp"

#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <climits>
#include <cstdint>
#include <cstdio>
#include <iostream>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

using json = nlohmann::json;

namespace {

struct Experiment {
    std::string id;
    int p = 1;
    json runs = json::array();
};

std::string trim(const std::string& s) {
    size_t start = 0;
    while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start]))) {
        ++start;
    }
    size_t end = s.size();
    while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1]))) {
        --end;
    }
    return s.substr(start, end - start);
}

int hex_value(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

std::string url_decode(const std::string& in) {
    std::string out;
    out.reserve(in.size());
    for (size_t i = 0; i < in.size(); ++i) {
        if (in[i] == '%' && i + 2 < in.size()) {
            int hi = hex_value(in[i + 1]);
            int lo = hex_value(in[i + 2]);
            if (hi >= 0 && lo >= 0) {
                out.push_back(static_cast<char>((hi << 4) | lo));
                i += 2;
                continue;
            }
        }
        out.push_back(in[i]);
    }
    return out;
}

bool extract_int_in_range(const json& val, int min_v, int max_v, int& out) {
    if (val.is_number_unsigned()) {
        uint64_t u = val.get<uint64_t>();
        if (u < static_cast<uint64_t>(min_v) || u > static_cast<uint64_t>(max_v)) {
            return false;
        }
        out = static_cast<int>(u);
        return true;
    }
    if (val.is_number_integer()) {
        int64_t s = val.get<int64_t>();
        if (s < min_v || s > max_v) {
            return false;
        }
        out = static_cast<int>(s);
        return true;
    }
    return false;
}

std::string shell_single_quote(const std::string& path) {
    std::string quoted = "'";
    for (char c : path) {
        if (c == '\'') {
            quoted += "'\\''";
        } else {
            quoted += c;
        }
    }
    quoted += "'";
    return quoted;
}

std::string find_mpi_binary(const char* argv0) {
    if (argv0 != nullptr) {
        std::string exe_path(argv0);
        size_t slash = exe_path.find_last_of('/');
        if (slash != std::string::npos) {
            std::string sibling = exe_path.substr(0, slash + 1) + "mpi_stats";
            if (access(sibling.c_str(), X_OK) == 0) {
                return sibling;
            }
        }
    }
    if (access("./build/mpi_stats", X_OK) == 0) {
        return "./build/mpi_stats";
    }
    return "./mpi_stats";
}

std::string find_frontend_dir() {
    if (access("frontend/index.html", R_OK) == 0) {
        return "frontend";
    }
    if (access("../frontend/index.html", R_OK) == 0) {
        return "../frontend";
    }
    return "frontend";
}

bool run_mpi_stats(const std::string& quoted_bin, int p, int n, std::string& stdout_out, int& exit_code) {
    std::vector<char> cmd(quoted_bin.size() + 128);
    int written = std::snprintf(
        cmd.data(),
        cmd.size(),
        "mpirun --use-hwthread-cpus -np %d %s --n %d --json",
        p,
        quoted_bin.c_str(),
        n
    );
    if (written <= 0 || static_cast<size_t>(written) >= cmd.size()) {
        exit_code = -1;
        return false;
    }

    FILE* pipe = popen(cmd.data(), "r");
    if (!pipe) {
        exit_code = -1;
        return false;
    }

    stdout_out.clear();
    char buf[4096];
    while (size_t bytes = std::fread(buf, 1, sizeof(buf), pipe)) {
        stdout_out.append(buf, bytes);
    }

    int status = pclose(pipe);
    if (WIFEXITED(status)) {
        exit_code = WEXITSTATUS(status);
    } else {
        exit_code = -1;
    }
    return exit_code == 0;
}

void send_json(httplib::Response& res, int status, const json& body) {
    res.status = status;
    res.set_content(body.dump(), "application/json");
}

}  // namespace

int main(int /*argc*/, char* argv[]) {
    const unsigned int hw = std::thread::hardware_concurrency();
    const int max_threads = (hw > 0) ? static_cast<int>(std::min<unsigned int>(hw, INT_MAX)) : 1;

    const std::string mpi_bin = find_mpi_binary(argv[0]);
    const std::string quoted_mpi_bin = shell_single_quote(mpi_bin);
    const std::string frontend_dir = find_frontend_dir();

    std::mutex store_mutex;
    std::unordered_map<std::string, Experiment> experiments;
    std::vector<std::string> experiment_order;
    size_t next_exp_num = 1;

    httplib::Server server;

    server.Get("/api/system", [max_threads](const httplib::Request&, httplib::Response& res) {
        send_json(res, 200, json{{"max_threads", max_threads}});
    });

    server.Get("/api/experiments", [&](const httplib::Request&, httplib::Response& res) {
        json list = json::array();
        {
            std::lock_guard<std::mutex> lock(store_mutex);
            for (const std::string& id : experiment_order) {
                const Experiment& exp = experiments.at(id);
                list.push_back(json{
                    {"id", exp.id},
                    {"p", exp.p},
                    {"runs", exp.runs}
                });
            }
        }
        send_json(res, 200, list);
    });

    server.Post("/api/experiments", [&](const httplib::Request& req, httplib::Response& res) {
        json body;
        try {
            body = json::parse(req.body);
        } catch (...) {
            send_json(res, 400, json{{"error", "Invalid JSON body."}});
            return;
        }

        if (!body.is_object() || !body.contains("p")) {
            send_json(res, 400, json{{"error", "Field 'p' is required."}});
            return;
        }

        int p = 0;
        if (!extract_int_in_range(body["p"], 1, max_threads, p)) {
            send_json(res, 400, json{
                {"error", "Field 'p' must be an integer between 1 and " + std::to_string(max_threads) + "."}
            });
            return;
        }

        std::string requested_id;
        if (body.contains("id") && !body["id"].is_null()) {
            if (!body["id"].is_string()) {
                send_json(res, 400, json{{"error", "Field 'id' must be a string."}});
                return;
            }
            requested_id = trim(body["id"].get<std::string>());
            if (requested_id.size() > 64) {
                send_json(res, 400, json{{"error", "Experiment ID must be at most 64 characters."}});
                return;
            }
        }

        json created;
        {
            std::lock_guard<std::mutex> lock(store_mutex);
            std::string exp_id = requested_id;
            if (exp_id.empty()) {
                do {
                    exp_id = "EXP-" + std::to_string(next_exp_num++);
                } while (experiments.count(exp_id) > 0);
            } else if (experiments.count(exp_id) > 0) {
                send_json(res, 409, json{
                    {"error", "Experiment '" + exp_id + "' already exists and its P is locked."}
                });
                return;
            }

            Experiment exp{exp_id, p, json::array()};
            created = json{{"id", exp.id}, {"p", exp.p}, {"runs", exp.runs}};
            experiments.emplace(exp_id, std::move(exp));
            experiment_order.push_back(exp_id);
        }

        send_json(res, 201, created);
    });

    server.Post(R"(/api/experiments/([^/]+)/run)", [&](const httplib::Request& req, httplib::Response& res) {
        if (req.matches.size() < 2) {
            send_json(res, 400, json{{"error", "Missing experiment ID."}});
            return;
        }
        const std::string exp_id = url_decode(req.matches[1].str());

        json body;
        try {
            body = json::parse(req.body);
        } catch (...) {
            send_json(res, 400, json{{"error", "Invalid JSON body."}});
            return;
        }

        if (!body.is_object() || !body.contains("n")) {
            send_json(res, 400, json{{"error", "Field 'n' is required."}});
            return;
        }

        int n = 0;
        if (!extract_int_in_range(body["n"], 1, INT_MAX, n)) {
            send_json(res, 400, json{{"error", "Field 'n' must be an integer >= 1."}});
            return;
        }

        // Always use the locked P from memory; ignore any 'p' in the request body.
        int locked_p = 0;
        {
            std::lock_guard<std::mutex> lock(store_mutex);
            auto it = experiments.find(exp_id);
            if (it == experiments.end()) {
                send_json(res, 404, json{{"error", "Experiment '" + exp_id + "' not found."}});
                return;
            }
            locked_p = it->second.p;
        }

        std::string output;
        int exit_code = 0;
        if (!run_mpi_stats(quoted_mpi_bin, locked_p, n, output, exit_code)) {
            send_json(res, 500, json{
                {"error", "MPI execution failed (exit code " + std::to_string(exit_code) +
                          "). Check server stderr for details."}
            });
            return;
        }

        json run_result;
        try {
            run_result = json::parse(output);
        } catch (...) {
            send_json(res, 500, json{{"error", "Failed to parse JSON output from mpi_stats."}});
            return;
        }

        {
            std::lock_guard<std::mutex> lock(store_mutex);
            auto it = experiments.find(exp_id);
            if (it == experiments.end()) {
                send_json(res, 404, json{{"error", "Experiment no longer exists."}});
                return;
            }
            it->second.runs.push_back(run_result);
        }

        send_json(res, 200, run_result);
    });

    if (!server.set_mount_point("/", frontend_dir)) {
        std::cerr << "Error: could not mount frontend directory '" << frontend_dir << "'.\n";
        return 1;
    }

    std::cout << "Parallel Statistics Lab listening on http://localhost:8080\n"
              << "  max_threads : " << max_threads << "\n"
              << "  mpi_stats   : " << mpi_bin << "\n"
              << "  frontend    : " << frontend_dir << std::endl;

    if (!server.listen("127.0.0.1", 8080)) {
        std::cerr << "Error: failed to bind to 127.0.0.1:8080.\n";
        return 1;
    }

    return 0;
}