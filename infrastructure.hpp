// ═══════════════════════════════════════════════════════════════════════════════
// HABER-GENIUS 7.0: INFRASTRUCTURE MODULE
// ═══════════════════════════════════════════════════════════════════════════════

#ifndef HABER_INFRASTRUCTURE_HPP
#define HABER_INFRASTRUCTURE_HPP

#include "haber_types.hpp"
#include <iostream>
#include <fstream>
#include <sstream>
#include <iomanip>
#include <map>
#include <mutex>
#include <chrono>

namespace haber {
namespace infra {

// ═══════════════════════════════════════════════════════════════════════════════
// LOGGING SYSTEM
// ═══════════════════════════════════════════════════════════════════════════════

enum class LogLevel { TRACE=0, DEBUG=1, INFO=2, WARNING=3, ERROR=4, CRITICAL=5 };

class Logger {
    static std::mutex mtx_;
    static std::ofstream file_;
    static LogLevel min_level_;
    
public:
    static void init(const std::string& path, LogLevel lv = LogLevel::INFO) {
        std::lock_guard<std::mutex> lock(mtx_);
        min_level_ = lv;
        file_.open(path, std::ios::app);
    }
    
    static void log(LogLevel lv, const std::string& component, const std::string& msg) {
        if (lv < min_level_) return;
        std::lock_guard<std::mutex> lock(mtx_);
        
        static const char* names[] = {"TRACE", "DEBUG", "INFO", "WARN", "ERROR", "CRIT"};
        auto now = std::chrono::system_clock::now();
        auto t = std::chrono::system_clock::to_time_t(now);
        
        std::ostringstream oss;
        oss << std::put_time(std::localtime(&t), "%Y-%m-%d %H:%M:%S") 
            << " [" << names[int(lv)] << "][" << component << "] " << msg;
        
        std::string line = oss.str();
        if (file_.is_open()) file_ << line << std::endl;
        (lv >= LogLevel::WARNING ? std::cerr : std::cout) << line << std::endl;
    }
    
    static void close() {
        std::lock_guard<std::mutex> lock(mtx_);
        if (file_.is_open()) file_.close();
    }
};

std::mutex Logger::mtx_;
std::ofstream Logger::file_;
LogLevel Logger::min_level_ = LogLevel::INFO;

#define LOG_T(c, m) haber::infra::Logger::log(haber::infra::LogLevel::TRACE, c, m)
#define LOG_D(c, m) haber::infra::Logger::log(haber::infra::LogLevel::DEBUG, c, m)
#define LOG_I(c, m) haber::infra::Logger::log(haber::infra::LogLevel::INFO, c, m)
#define LOG_W(c, m) haber::infra::Logger::log(haber::infra::LogLevel::WARNING, c, m)
#define LOG_E(c, m) haber::infra::Logger::log(haber::infra::LogLevel::ERROR, c, m)
#define LOG_C(c, m) haber::infra::Logger::log(haber::infra::LogLevel::CRITICAL, c, m)

// ═══════════════════════════════════════════════════════════════════════════════
// CONFIGURATION SYSTEM
// ═══════════════════════════════════════════════════════════════════════════════

class ConfigManager {
    std::map<std::string, double> numeric_params_;
    std::map<std::string, std::string> string_params_;
    mutable std::mutex mtx_;
    
public:
    void load_defaults() {
        std::lock_guard<std::mutex> lock(mtx_);
        
        // Physical constants
        numeric_params_["R_GAS"] = 8.314462618;
        numeric_params_["DH_RXN"] = -45940.0;
        numeric_params_["E_ACT"] = 170000.0;
        numeric_params_["A_PRE"] = 8.849e14;
        
        // Operating limits
        numeric_params_["T_MAX"] = 793.15;
        numeric_params_["T_MIN"] = 623.15;
        numeric_params_["P_MAX"] = 250.0;
        numeric_params_["P_MIN"] = 100.0;
        
        // MPC settings
        numeric_params_["MPC_HORIZON"] = 8;
        numeric_params_["MPC_SAMPLE_TIME"] = 0.5;
        numeric_params_["PSO_PARTICLES"] = 64;
        numeric_params_["PSO_ITERATIONS"] = 100;
        
        // Safety settings
        numeric_params_["SAFETY_SAMPLES"] = 10000;
        numeric_params_["RISK_TOLERANCE"] = 1e-4;
        
        LOG_I("Config", "Default configuration loaded");
    }
    
    bool load_file(const std::string& path) {
        std::ifstream f(path);
        if (!f) {
            LOG_W("Config", "Configuration file not found: " + path);
            return false;
        }
        
        std::lock_guard<std::mutex> lock(mtx_);
        std::string line, key;
        double val;
        
        while (std::getline(f, line)) {
            if (line.empty() || line[0] == '#') continue;
            std::istringstream iss(line);
            if (iss >> key >> val) {
                numeric_params_[key] = val;
            }
        }
        
        LOG_I("Config", "Configuration loaded from: " + path);
        return true;
    }
    
    bool save_file(const std::string& path) const {
        std::lock_guard<std::mutex> lock(mtx_);
        std::ofstream f(path);
        if (!f) return false;
        
        f << "# HABER-GENIUS 7.0 Configuration\n";
        f << "# Generated: " << __DATE__ << " " << __TIME__ << "\n\n";
        
        for (const auto& [k, v] : numeric_params_) {
            f << k << " " << std::scientific << std::setprecision(6) << v << "\n";
        }
        return true;
    }
    
    double get(const std::string& key, double default_val = 0.0) const {
        std::lock_guard<std::mutex> lock(mtx_);
        auto it = numeric_params_.find(key);
        return (it != numeric_params_.end()) ? it->second : default_val;
    }
    
    void set(const std::string& key, double val) {
        std::lock_guard<std::mutex> lock(mtx_);
        numeric_params_[key] = val;
    }
};

// ═══════════════════════════════════════════════════════════════════════════════
// STATE PERSISTENCE
// ═══════════════════════════════════════════════════════════════════════════════

class CheckpointManager {
public:
    static bool save(const std::string& path, const PlantState& state,
                    const std::array<CatalystBed, 4>& catalysts) {
        try {
            std::ofstream f(path, std::ios::binary);
            if (!f) return false;
            
            // Header
            const char magic[] = "HG7_CKPT";
            f.write(magic, 8);
            
            uint32_t version = 1;
            f.write(reinterpret_cast<const char*>(&version), sizeof(version));
            
            // Timestamp
            auto now = std::chrono::system_clock::now().time_since_epoch().count();
            f.write(reinterpret_cast<const char*>(&now), sizeof(now));
            
            // State data
            f.write(reinterpret_cast<const char*>(&state.reactor_inlet), sizeof(Stream));
            f.write(reinterpret_cast<const char*>(&state.reactor_outlet), sizeof(Stream));
            f.write(reinterpret_cast<const char*>(&state.system_state), sizeof(SystemState));
            
            // Catalyst data
            for (const auto& cat : catalysts) {
                f.write(reinterpret_cast<const char*>(&cat), sizeof(CatalystBed));
            }
            
            LOG_I("Checkpoint", "State saved to: " + path);
            return true;
        } catch (...) {
            LOG_E("Checkpoint", "Failed to save state");
            return false;
        }
    }
    
    static bool load(const std::string& path, PlantState& state,
                    std::array<CatalystBed, 4>& catalysts) {
        try {
            std::ifstream f(path, std::ios::binary);
            if (!f) return false;
            
            char magic[8];
            f.read(magic, 8);
            if (std::string(magic, 8) != "HG7_CKPT") {
                LOG_E("Checkpoint", "Invalid checkpoint file format");
                return false;
            }
            
            uint32_t version;
            f.read(reinterpret_cast<char*>(&version), sizeof(version));
            
            int64_t timestamp;
            f.read(reinterpret_cast<char*>(&timestamp), sizeof(timestamp));
            
            f.read(reinterpret_cast<char*>(&state.reactor_inlet), sizeof(Stream));
            f.read(reinterpret_cast<char*>(&state.reactor_outlet), sizeof(Stream));
            f.read(reinterpret_cast<char*>(&state.system_state), sizeof(SystemState));
            
            for (auto& cat : catalysts) {
                f.read(reinterpret_cast<char*>(&cat), sizeof(CatalystBed));
            }
            
            LOG_I("Checkpoint", "State restored from: " + path);
            return true;
        } catch (...) {
            LOG_E("Checkpoint", "Failed to load state");
            return false;
        }
    }
};

// ═══════════════════════════════════════════════════════════════════════════════
// SIMULATED PROCESS I/O (FOR TESTING)
// ═══════════════════════════════════════════════════════════════════════════════

class SimulatedProcessIO : public IProcessIO {
    PlantState simulated_state_;
    bool connected_ = false;
    std::mutex mtx_;
    
public:
    bool read_analog(const std::string& tag, double& value, MeasurementQuality& quality) override {
        std::lock_guard<std::mutex> lock(mtx_);
        quality = MeasurementQuality();  // Good quality
        
        if (tag == "TI-101") { value = simulated_state_.reactor_inlet.T; return true; }
        if (tag == "TI-102") { value = simulated_state_.reactor_outlet.T; return true; }
        if (tag == "PI-101") { value = simulated_state_.reactor_inlet.P; return true; }
        if (tag == "FI-101") { value = simulated_state_.reactor_inlet.F; return true; }
        
        return false;
    }
    
    bool read_digital(const std::string& tag, bool& value) override {
        value = false;
        return true;
    }
    
    bool write_analog(const std::string& tag, double value) override {
        return true;  // Accept all writes in simulation
    }
    
    bool write_digital(const std::string& tag, bool value) override {
        return true;
    }
    
    bool read_all(PlantState& state) override {
        std::lock_guard<std::mutex> lock(mtx_);
        state = simulated_state_;
        return true;
    }
    
    bool write_all(const ControlAction& action) override {
        return true;
    }
    
    bool connect() override {
        connected_ = true;
        LOG_I("SimIO", "Simulated I/O connected");
        return true;
    }
    
    bool disconnect() override {
        connected_ = false;
        return true;
    }
    
    bool is_connected() const override { return connected_; }
    std::string get_status() const override { return connected_ ? "Connected (Simulated)" : "Disconnected"; }
    
    void update_simulation(const PlantState& state) {
        std::lock_guard<std::mutex> lock(mtx_);
        simulated_state_ = state;
    }
};

// ═══════════════════════════════════════════════════════════════════════════════
// CSV HISTORIAN (SIMPLE FILE-BASED)
// ═══════════════════════════════════════════════════════════════════════════════

class CSVHistorian : public IHistorian {
    std::ofstream state_file_;
    std::ofstream action_file_;
    std::ofstream alarm_file_;
    std::ofstream event_file_;
    std::mutex mtx_;
    
public:
    bool init(const std::string& prefix) {
        std::lock_guard<std::mutex> lock(mtx_);
        
        state_file_.open(prefix + "_states.csv");
        action_file_.open(prefix + "_actions.csv");
        alarm_file_.open(prefix + "_alarms.csv");
        event_file_.open(prefix + "_events.csv");
        
        if (state_file_) {
            state_file_ << "Timestamp,T_inlet,T_outlet,P,F,y_NH3,Production,Profit\n";
        }
        if (action_file_) {
            action_file_ << "Timestamp,T1,T2,T3,T4,P_sp,Purge,Recycle\n";
        }
        if (alarm_file_) {
            alarm_file_ << "Timestamp,Tag,Priority,Message\n";
        }
        if (event_file_) {
            event_file_ << "Timestamp,Source,Message\n";
        }
        
        return state_file_.is_open() && action_file_.is_open();
    }
    
    bool log_state(const PlantState& state) override {
        std::lock_guard<std::mutex> lock(mtx_);
        if (!state_file_) return false;
        
        auto now = std::chrono::system_clock::now();
        auto t = std::chrono::system_clock::to_time_t(now);
        
        state_file_ << std::put_time(std::localtime(&t), "%Y-%m-%d %H:%M:%S") << ","
                    << state.reactor_inlet.T << ","
                    << state.reactor_outlet.T << ","
                    << state.reactor_inlet.P << ","
                    << state.reactor_inlet.F << ","
                    << state.reactor_outlet.comp.y[2] << ","
                    << state.production_rate.value << ","
                    << state.current_profit_rate << "\n";
        state_file_.flush();
        return true;
    }
    
    bool log_action(const ControlAction& action) override {
        std::lock_guard<std::mutex> lock(mtx_);
        if (!action_file_) return false;
        
        auto now = std::chrono::system_clock::now();
        auto t = std::chrono::system_clock::to_time_t(now);
        
        action_file_ << std::put_time(std::localtime(&t), "%Y-%m-%d %H:%M:%S") << ","
                     << action.bed_inlet_temps[0] << ","
                     << action.bed_inlet_temps[1] << ","
                     << action.bed_inlet_temps[2] << ","
                     << action.bed_inlet_temps[3] << ","
                     << action.pressure_sp << ","
                     << action.purge_fraction_sp << ","
                     << action.recycle_ratio_sp << "\n";
        action_file_.flush();
        return true;
    }
    
    bool log_alarm(const std::string& tag, AlarmPriority priority,
                  const std::string& message) override {
        std::lock_guard<std::mutex> lock(mtx_);
        if (!alarm_file_) return false;
        
        static const char* prio_names[] = {"DIAG", "LOW", "MED", "HIGH", "CRIT"};
        
        auto now = std::chrono::system_clock::now();
        auto t = std::chrono::system_clock::to_time_t(now);
        
        alarm_file_ << std::put_time(std::localtime(&t), "%Y-%m-%d %H:%M:%S") << ","
                    << tag << ","
                    << prio_names[int(priority)] << ","
                    << "\"" << message << "\"\n";
        alarm_file_.flush();
        return true;
    }
    
    bool log_event(const std::string& source, const std::string& message) override {
        std::lock_guard<std::mutex> lock(mtx_);
        if (!event_file_) return false;
        
        auto now = std::chrono::system_clock::now();
        auto t = std::chrono::system_clock::to_time_t(now);
        
        event_file_ << std::put_time(std::localtime(&t), "%Y-%m-%d %H:%M:%S") << ","
                    << source << ","
                    << "\"" << message << "\"\n";
        event_file_.flush();
        return true;
    }
    
    std::vector<PlantState> query_history(
        std::chrono::system_clock::time_point start,
        std::chrono::system_clock::time_point end) override {
        // Not implemented for CSV - would need to parse files
        return {};
    }
    
    void close() {
        std::lock_guard<std::mutex> lock(mtx_);
        if (state_file_.is_open()) state_file_.close();
        if (action_file_.is_open()) action_file_.close();
        if (alarm_file_.is_open()) alarm_file_.close();
        if (event_file_.is_open()) event_file_.close();
    }
};

} // namespace infra
} // namespace haber

#endif // HABER_INFRASTRUCTURE_HPP
