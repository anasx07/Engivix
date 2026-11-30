#pragma once
#include "Engivix/Core.h"
#include <string>
#include <chrono>
#include <algorithm>
#include <fstream>
#include <thread>
#include <mutex>
#include <atomic>
#include <sstream>
#include <iomanip>

namespace Engivix {

    struct ProfileResult {
        std::string Name;
        long long Start;
        long long Elapsed;
        uint32_t ThreadID;
    };

    struct InstrumentationSession {
        std::string Name;
    };

    class Instrumentor {
    private:
        std::mutex m_Mutex;
        InstrumentationSession* m_CurrentSession = nullptr;
        std::ofstream m_OutputStream;
        int m_ProfileCount = 0;
        std::atomic<bool> m_ActiveSession{false};

        Instrumentor() = default;
        ~Instrumentor() { EndSession(); }

    public:
        static ENG_FOUNDATION_API Instrumentor& Get();

        Instrumentor(const Instrumentor&) = delete;
        Instrumentor& operator=(const Instrumentor&) = delete;

        void BeginSession(const std::string& name, const std::string& filepath = "results.json") {
            std::lock_guard<std::mutex> lock(m_Mutex);
            if (m_CurrentSession) {
                InternalEndSession();
            }
            m_OutputStream.open(filepath);
            if (m_OutputStream.is_open()) {
                m_CurrentSession = new InstrumentationSession{ name };
                m_ActiveSession.store(true, std::memory_order_release);
                WriteHeader();
            }
        }

        void EndSession() {
            std::lock_guard<std::mutex> lock(m_Mutex);
            InternalEndSession();
        }

        void WriteProfile(const ProfileResult& result) {
            std::lock_guard<std::mutex> lock(m_Mutex);
            if (!m_CurrentSession || !m_OutputStream.is_open()) return;

            std::stringstream json;
            std::string name = result.Name;
            std::replace(name.begin(), name.end(), '"', '\'');

            if (m_ProfileCount++ > 0)
                json << ",";

            json << "{"
                 << "\"cat\":\"function\","
                 << "\"dur\":" << result.Elapsed << ','
                 << "\"name\":\"" << name << "\","
                 << "\"ph\":\"X\","
                 << "\"pid\":0,"
                 << "\"tid\":" << result.ThreadID << ','
                 << "\"ts\":" << result.Start
                 << "}";

            m_OutputStream << json.str();
        }

        bool IsSessionActive() const {
            return m_ActiveSession.load(std::memory_order_relaxed);
        }

    private:
        void WriteHeader() {
            m_OutputStream << "{\"otherData\": {},\"traceEvents\":[";
            m_OutputStream.flush();
        }

        void WriteFooter() {
            m_OutputStream << "]}";
            m_OutputStream.flush();
        }

        void InternalEndSession() {
            if (m_CurrentSession) {
                WriteFooter();
                m_OutputStream.close();
                delete m_CurrentSession;
                m_CurrentSession = nullptr;
                m_ProfileCount = 0;
                m_ActiveSession.store(false, std::memory_order_release);
            }
        }
    };

    class ProfileTimer {
    public:
        ProfileTimer(const char* name)
            : m_Name(name), m_Stopped(!Instrumentor::Get().IsSessionActive()) {
            if (!m_Stopped) {
                m_StartTimepoint = std::chrono::steady_clock::now();
            }
        }

        ~ProfileTimer() {
            if (!m_Stopped)
                Stop();
        }

        void Stop() {
            if (!Instrumentor::Get().IsSessionActive()) {
                m_Stopped = true;
                return;
            }

            auto endTimepoint = std::chrono::steady_clock::now();

            long long start = std::chrono::time_point_cast<std::chrono::microseconds>(m_StartTimepoint).time_since_epoch().count();
            long long end = std::chrono::time_point_cast<std::chrono::microseconds>(endTimepoint).time_since_epoch().count();
            long long duration = end - start;

            uint32_t threadID = (uint32_t)std::hash<std::thread::id>{}(std::this_thread::get_id());
            Instrumentor::Get().WriteProfile({ m_Name, start, duration, threadID });

            m_Stopped = true;
        }

    private:
        const char* m_Name;
        std::chrono::time_point<std::chrono::steady_clock> m_StartTimepoint;
        bool m_Stopped;
    };

} // namespace Engivix

#ifndef ENG_PROFILE
    #if defined(ENG_DEBUG) || defined(_DEBUG)
        #define ENG_PROFILE 1
    #else
        #define ENG_PROFILE 0
    #endif
#endif
#if ENG_PROFILE
    #define ENG_PROFILE_BEGIN_SESSION(name, filepath) ::Engivix::Instrumentor::Get().BeginSession(name, filepath)
    #define ENG_PROFILE_END_SESSION()                 ::Engivix::Instrumentor::Get().EndSession()
    #define ENG_CONCAT_IMPL(a, b) a##b
    #define ENG_CONCAT(a, b) ENG_CONCAT_IMPL(a, b)
    #define ENG_PROFILE_SCOPE(name)                   ::Engivix::ProfileTimer ENG_CONCAT(timer, __LINE__)(name)
    #define ENG_PROFILE_FUNCTION()                    ENG_PROFILE_SCOPE(__FUNCTION__)
    #define ENG_PROFILE_FRAME(name)                   ENG_PROFILE_SCOPE(name)
#else
    #define ENG_PROFILE_BEGIN_SESSION(name, filepath)
    #define ENG_PROFILE_END_SESSION()
    #define ENG_PROFILE_SCOPE(name)
    #define ENG_PROFILE_FUNCTION()
    #define ENG_PROFILE_FRAME(name)
#endif
