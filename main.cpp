#include <httplib.h>
#include <arpa/inet.h>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <ifaddrs.h>
#include <iostream>
#include <map>
#include <net/if.h>
#include <sstream>
#include <string>
#include <sys/statvfs.h>
#include <sys/sysinfo.h>
#include <unistd.h>

namespace fs = std::filesystem;

struct InterfaceInfo {
    std::string name;
    std::string mac = "N/A";
    std::string ipv4 = "N/A";
    std::string state = "unknown";
};

struct DiskInfo {
    std::string mount = "/";
    uint64_t totalMB = 0;
    uint64_t freeMB = 0;
    uint64_t availableMB = 0;
    double usedPercent = 0.0;
};

std::string readFileLine(const std::string& path) {
    std::ifstream file(path);
    std::string line;
    if (file && std::getline(file, line)) return line;
    return "";
}

double getCpuTempC() {
    std::string raw = readFileLine("/sys/class/thermal/thermal_zone0/temp");
    return raw.empty() ? -1.0 : std::stod(raw) / 1000.0;
}

std::string getHostname() {
    char buf[256];
    if (gethostname(buf, sizeof(buf)) == 0) return std::string(buf);
    return "unknown";
}

std::map<std::string, InterfaceInfo> getNetworkInterfaces() {
    std::map<std::string, InterfaceInfo> ifaces;

    // 1. Read MAC addresses and operstate from /sys/class/net
    if (fs::exists("/sys/class/net")) {
        for (const auto& entry : fs::directory_iterator("/sys/class/net")) {
            std::string name = entry.path().filename().string();
            ifaces[name].name = name;
            std::string mac = readFileLine(entry.path().string() + "/address");
            if (!mac.empty()) ifaces[name].mac = mac;
            std::string state = readFileLine(entry.path().string() + "/operstate");
            if (!state.empty()) ifaces[name].state = state;
        }
    }

    // 2. Read IPv4 addresses via getifaddrs
    struct ifaddrs* ifaddr = nullptr;
    if (getifaddrs(&ifaddr) == 0) {
        for (struct ifaddrs* ifa = ifaddr; ifa != nullptr; ifa = ifa->ifa_next) {
            if (!ifa->ifa_addr || ifa->ifa_addr->sa_family != AF_INET) continue;
            char ip[INET_ADDRSTRLEN];
            void* addrPtr = &((struct sockaddr_in*)ifa->ifa_addr)->sin_addr;
            inet_ntop(AF_INET, addrPtr, ip, sizeof(ip));
            ifaces[ifa->ifa_name].name = ifa->ifa_name;
            ifaces[ifa->ifa_name].ipv4 = ip;
        }
        freeifaddrs(ifaddr);
    }
    return ifaces;
}

DiskInfo getDiskInfo(const std::string& path = "/") {
    DiskInfo disk;
    disk.mount = path;

    struct statvfs stat{};
    if (statvfs(path.c_str(), &stat) != 0) {
        return disk;
    }

    const uint64_t blockSize = stat.f_frsize > 0 ? stat.f_frsize : stat.f_bsize;
    const uint64_t totalBytes = static_cast<uint64_t>(stat.f_blocks) * blockSize;
    const uint64_t freeBytes = static_cast<uint64_t>(stat.f_bfree) * blockSize;
    const uint64_t availBytes = static_cast<uint64_t>(stat.f_bavail) * blockSize;
    const uint64_t usedBytes = totalBytes >= freeBytes ? totalBytes - freeBytes : 0;

    constexpr uint64_t bytesPerMB = 1024ULL * 1024ULL;
    disk.totalMB = totalBytes / bytesPerMB;
    disk.freeMB = freeBytes / bytesPerMB;
    disk.availableMB = availBytes / bytesPerMB;
    if (totalBytes > 0) {
        double pct = (static_cast<double>(usedBytes) * 100.0) / static_cast<double>(totalBytes);
        disk.usedPercent = std::round(pct * 10.0) / 10.0;
    }
    return disk;
}

std::string buildJson() {
    struct sysinfo info{};
    sysinfo(&info);

    double tempC = getCpuTempC();
    double totalRamMB = (info.totalram * info.mem_unit) / (1024.0 * 1024.0);
    double freeRamMB = (info.freeram * info.mem_unit) / (1024.0 * 1024.0);
    double load1 = info.loads[0] / 65536.0;

    auto ifaces = getNetworkInterfaces();
    auto disk = getDiskInfo("/");

    std::ostringstream json;
    json << "{\n"
         << "  \"hostname\": \"" << getHostname() << "\",\n"
         << "  \"cpu_temp_c\": " << tempC << ",\n"
         << "  \"uptime_sec\": " << info.uptime << ",\n"
         << "  \"load_1m\": " << load1 << ",\n"
         << "  \"ram_total_mb\": " << (int)totalRamMB << ",\n"
         << "  \"ram_free_mb\": " << (int)freeRamMB << ",\n"
         << "  \"disk\": {\n"
         << "    \"mount\": \"" << disk.mount << "\",\n"
         << "    \"total_mb\": " << disk.totalMB << ",\n"
         << "    \"free_mb\": " << disk.freeMB << ",\n"
         << "    \"available_mb\": " << disk.availableMB << ",\n"
         << "    \"used_percent\": " << disk.usedPercent << "\n"
         << "  },\n"
         << "  \"interfaces\": [\n";

    size_t i = 0;
    for (const auto& [name, iface] : ifaces) {
        json << "    {\"name\": \"" << iface.name << "\", "
             << "\"state\": \"" << iface.state << "\", "
             << "\"ip\": \"" << iface.ipv4 << "\", "
             << "\"mac\": \"" << iface.mac << "\"}"
             << (++i < ifaces.size() ? "," : "") << "\n";
    }
    json << "  ]\n}";
    return json.str();
}

int main() {
    httplib::Server svr;

    // JSON endpoint
    svr.Get("/api/info", [](const httplib::Request&, httplib::Response& res) {
        res.set_content(buildJson(), "application/json");
    });

    // Simple auto-refreshing HTML dashboard
    svr.Get("/", [](const httplib::Request&, httplib::Response& res) {
        std::string html = R"(
<!DOCTYPE html>
<html>
<head>
  <title>RPi 4B System Monitor</title>
  <meta http-equiv="refresh" content="5">
  <style>
    body { font-family: system-ui, sans-serif; background: #121212; color: #eee; padding: 2rem; }
    pre { background: #1e1e1e; padding: 1rem; border-radius: 8px; border: 1px solid #333; }
  </style>
</head>
<body>
  <h2>Raspberry Pi 4B Telemetry (Auto-refreshes every 5s)</h2>
  <pre>)" + buildJson() + R"(</pre>
</body>
</html>)";
        res.set_content(html, "text/html");
    });

    std::cout << "Starting RPi Telemetry Server on http://0.0.0";
    svr.listen("0.0.0.0", 8080);
    return 0;
}
