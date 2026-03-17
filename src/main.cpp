#include "config.h"
#include "logger.h"
#include "tray_app.h"
#include "first_run_dialog.h"
#include "utils.h"
#include "socks5_server.h"
#include "proxy_logic.h"
#include "connection_manager.h"
#include <QApplication>
#include <QMessageBox>
#include <QFile>
#include <QTimer>
#include <QDesktopServices>
#include <QUrl>
#include <boost/asio.hpp>
#include <thread>
#include <csignal>
#include <iostream>
#include <exception>

#ifdef _WIN32
#include <windows.h>
#endif

namespace tgproxy {

static boost::asio::io_context* g_io_context = nullptr;
static ConnectionPool* g_pool = nullptr;

void signal_handler(int signal) {
    if (signal == SIGINT || signal == SIGTERM) {
        Logger::info("Shutting down...");
        if (g_io_context) {
            g_io_context->stop();
        }
    }
}

void run_proxy(const Config& config) {
    try {
        Logger::info("run_proxy: creating io_context");
        boost::asio::io_context io_context;
        g_io_context = &io_context;
        Logger::info("run_proxy: io_context created");
        
        std::signal(SIGINT, signal_handler);
        std::signal(SIGTERM, signal_handler);
        
        auto dc_mappings = config.parse_dc_mappings();
        Logger::info("run_proxy: dc_mappings parsed");
        
        Logger::info("==========================================================");
        Logger::info("  Telegram WS Bridge Proxy (C++)");
        Logger::info("  Listening on %s:%d", config.host.c_str(), config.port);
        Logger::info("  Target DC IPs:");
        for (const auto& [dc, ip] : dc_mappings) {
            Logger::info("    DC%d: %s", dc, ip.c_str());
        }
        Logger::info("==========================================================");
        Logger::info("  Configure Telegram Desktop:");
        Logger::info("    SOCKS5 proxy -> %s:%d (no user/pass)",
                    config.host.c_str(), config.port);
        Logger::info("==========================================================");
        
        // work_guard keeps io_context alive until explicitly stopped
        auto work = boost::asio::make_work_guard(io_context);
        
        ConnectionPool pool(io_context);
        g_pool = &pool;
        Logger::info("run_proxy: pool created");
        pool.warmup(dc_mappings);
        Logger::info("run_proxy: warmup done");
        
        auto proxy_logic = std::make_shared<ProxyLogic>(io_context, dc_mappings, &pool);
        Logger::info("run_proxy: proxy_logic created");
        
        Socks5Server server(io_context, config.host, config.port,
            [proxy_logic](std::shared_ptr<Socks5Session> session, const Socks5Request& req) {
                proxy_logic->dispatch_connection(session, req);
            });
        Logger::info("run_proxy: server created");
        
        server.start();
        Logger::info("run_proxy: server started");
        
        boost::asio::steady_timer stats_timer(io_context);
        auto print_stats_fn = std::make_shared<std::function<void(const boost::system::error_code&)>>();
        *print_stats_fn = [&stats_timer, proxy_logic, weak_fn = std::weak_ptr<std::function<void(const boost::system::error_code&)>>(print_stats_fn)](const boost::system::error_code& ec) {
            if (!ec) {
                Logger::info("Stats: %s", proxy_logic->stats().summary().c_str());
                stats_timer.expires_after(std::chrono::seconds(60));
                if (auto fn = weak_fn.lock()) {
                    stats_timer.async_wait(*fn);
                }
            }
        };
        stats_timer.expires_after(std::chrono::seconds(60));
        stats_timer.async_wait(*print_stats_fn);
        
        std::vector<std::thread> threads;
        unsigned int thread_count = std::thread::hardware_concurrency();
        if (thread_count < 2) thread_count = 2;
        
        Logger::info("Starting %d worker threads", thread_count);
        
        for (unsigned int i = 0; i < thread_count - 1; ++i) {
            threads.emplace_back([&io_context]() {
                try {
                    io_context.run();
                } catch (const std::exception& e) {
                    Logger::error("Worker thread exception: %s", e.what());
                    fprintf(stderr, "Worker thread exception: %s\n", e.what()); fflush(stderr);
                } catch (...) {
                    Logger::error("Worker thread unknown exception");
                    fprintf(stderr, "Worker thread unknown exception\n"); fflush(stderr);
                }
            });
        }

        Logger::info("run_proxy: io_context.run() starting");
        try {
            io_context.run();
        } catch (const std::exception& e) {
            Logger::error("Main proxy thread exception: %s", e.what());
            fprintf(stderr, "Main proxy thread exception: %s\n", e.what()); fflush(stderr);
        } catch (...) {
            Logger::error("Main proxy thread unknown exception");
            fprintf(stderr, "Main proxy thread unknown exception\n"); fflush(stderr);
        }
        Logger::info("run_proxy: io_context.run() finished");
        
        for (auto& t : threads) {
            if (t.joinable()) t.join();
        }
        
        Logger::info("Proxy stopped. Final stats: %s", proxy_logic->stats().summary().c_str());
        g_pool = nullptr;
    } catch (const std::exception& e) {
        Logger::error("FATAL ERROR in proxy thread: %s", e.what());
        fprintf(stderr, "FATAL ERROR in proxy thread: %s\n", e.what()); fflush(stderr);
    } catch (...) {
        Logger::error("FATAL ERROR: Unknown exception in proxy thread");
        fprintf(stderr, "FATAL ERROR: Unknown exception in proxy thread\n"); fflush(stderr);
    }
}

} // namespace tgproxy

int main(int argc, char* argv[]) {
    // Create app dir first, then redirect stderr for crash diagnostics
    std::string appdata = getenv("APPDATA") ? getenv("APPDATA") : ".";
    std::string wz_dir = appdata + "\\WzProxy";
    CreateDirectoryA(wz_dir.c_str(), nullptr);
    std::string crash_log = wz_dir + "\\crash.log";
    FILE* err_file = freopen(crash_log.c_str(), "w", stderr);
    if (!err_file) err_file = stderr; // fallback

    SetUnhandledExceptionFilter([](EXCEPTION_POINTERS* ep) -> LONG {
        fprintf(stderr, "UNHANDLED EXCEPTION: code=0x%08X addr=0x%p\n",
                ep->ExceptionRecord->ExceptionCode,
                ep->ExceptionRecord->ExceptionAddress);
        fflush(stderr);
        return EXCEPTION_EXECUTE_HANDLER;
    });

    std::set_terminate([]() {
        fprintf(stderr, "std::terminate called! Uncaught exception in some thread.\n");
        fflush(stderr);
        try {
            auto eptr = std::current_exception();
            if (eptr) {
                std::rethrow_exception(eptr);
            }
        } catch (const std::exception& e) {
            fprintf(stderr, "terminate reason: %s\n", e.what());
            fflush(stderr);
        } catch (...) {
            fprintf(stderr, "terminate reason: unknown exception\n");
            fflush(stderr);
        }
        std::abort();
    });

    fprintf(stderr, "main() started\n"); fflush(stderr);
    
    QApplication app(argc, argv);
    fprintf(stderr, "QApplication created\n"); fflush(stderr);
    app.setQuitOnLastWindowClosed(false);
    
    using namespace tgproxy;
    
    // Check for another instance
    if (InstanceLock::is_another_instance_running()) {
        QMessageBox::information(nullptr, "WzProxy",
            "Приложение уже запущено.");
        return 0;
    }
    
    InstanceLock instance_lock;
    if (!instance_lock.acquire()) {
        QMessageBox::critical(nullptr, "WzProxy",
            "Не удалось получить блокировку экземпляра.");
        return 1;
    }
    
    Config config;
    std::string config_path = get_config_path();
    
    if (!config.load(config_path)) {
        config.save(config_path);
    }
    
    Logger::init(get_log_path(), config.verbose);
    fprintf(stderr, "Logger initialized\n"); fflush(stderr);
    Logger::info("WzProxy starting...");
    Logger::info("Config: %s", config_path.c_str());
    Logger::info("Log: %s", get_log_path().c_str());
    
    // Check first run
    std::string first_run_marker = get_app_data_dir() + "/.first_run_done";
    bool is_first_run = !QFile::exists(QString::fromStdString(first_run_marker));

    TrayApp tray_app;
    fprintf(stderr, "TrayApp created\n"); fflush(stderr);
    tray_app.show();
    fprintf(stderr, "TrayApp shown\n"); fflush(stderr);

    // Start proxy in background thread (detached - no join needed)
    std::thread([config]() {
        Logger::info("Proxy thread: started");
        try {
            run_proxy(config);
        } catch (const std::exception& e) {
            Logger::error("Proxy thread crashed: %s", e.what());
        } catch (...) {
            Logger::error("Proxy thread crashed: unknown error");
        }
    }).detach();
    fprintf(stderr, "Proxy thread detached\n"); fflush(stderr);

    // Always show welcome dialog on startup
    {
        FirstRunDialog* first_run = new FirstRunDialog(&config);
        first_run->setAttribute(Qt::WA_DeleteOnClose);

        QObject::connect(first_run, &QDialog::accepted, [first_run, &config, first_run_marker]() {
            QFile marker(QString::fromStdString(first_run_marker));
            marker.open(QIODevice::WriteOnly);
            marker.close();

            if (first_run->shouldOpenInTelegram()) {
                QString url = QString("tg://socks?server=%1&port=%2")
                    .arg(QString::fromStdString(config.host))
                    .arg(config.port);
                QDesktopServices::openUrl(QUrl(url));
            }
        });

        first_run->show();
    }

    fprintf(stderr, "Setting up QTimer\n"); fflush(stderr);
    // Defer IPv6 check to avoid WSAStartup conflict with Boost.Asio at startup
    QTimer::singleShot(1000, [&]() {
        if (should_show_ipv6_warning()) {
            QMessageBox::information(nullptr, "WzProxy",
                "На вашем компьютере включена поддержка подключения по IPv6.\n\n"
                "Telegram может пытаться подключаться через IPv6, "
                "что не поддерживается и может привести к ошибкам.\n\n"
                "Если прокси не работает или в логах присутствуют ошибки, "
                "связанные с попытками подключения по IPv6 - "
                "попробуйте отключить IPv6 в настройках системы.\n\n"
                "Это предупреждение будет показано только один раз.");
            mark_ipv6_warning_shown();
        }
    });

    fprintf(stderr, "Calling app.exec()\n"); fflush(stderr);
    QObject::connect(&app, &QCoreApplication::aboutToQuit, []() {
        fprintf(stderr, "aboutToQuit signal received!\n"); fflush(stderr);
    });
    int result = app.exec();
    fprintf(stderr, "app.exec() returned\n"); fflush(stderr);

    Logger::info("Application shutting down...");

    if (g_io_context) {
        Logger::info("Stopping io_context...");
        g_io_context->stop();
    }

    Logger::info("Shutdown complete");
    Logger::shutdown();
    return result;
}
