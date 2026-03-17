#include "tray_app.h"
#include "settings_dialog.h"
#include "config.h"
#include "logger.h"
#include <QApplication>
#include <QIcon>
#include <QAction>
#include <QDesktopServices>
#include <QUrl>
#include <QMessageBox>
#include <QProcess>
#include <QPainter>
#include <thread>

namespace tgproxy {

extern void run_proxy(const Config& config);

TrayApp::TrayApp(QObject* parent)
    : QObject(parent)
    , config_(std::make_unique<Config>())
{
    std::string config_path = get_config_path();
    
    if (!config_->load(config_path)) {
        Logger::info("Config not found, creating default");
        config_->save(config_path);
    }
    
    Logger::info("WzProxy Tray starting...");
    
    createTrayIcon();
}

TrayApp::~TrayApp() {
    stopProxy();
    // Logger::shutdown() is called by main(), not here
}

void TrayApp::createTrayIcon() {
    tray_menu_ = std::make_unique<QMenu>();
    
    QString proxy_info = QString("Открыть в Telegram (%1:%2)")
        .arg(QString::fromStdString(config_->host))
        .arg(config_->port);
    
    auto openAction = tray_menu_->addAction(proxy_info);
    openAction->setFont(QFont(openAction->font().family(), 
                              openAction->font().pointSize(), 
                              QFont::Bold));
    connect(openAction, &QAction::triggered, this, &TrayApp::onOpenInTelegram);
    
    tray_menu_->addSeparator();
    
    auto restartAction = tray_menu_->addAction("Перезапустить прокси");
    connect(restartAction, &QAction::triggered, this, &TrayApp::onRestart);
    
    auto settingsAction = tray_menu_->addAction("Настройки...");
    connect(settingsAction, &QAction::triggered, this, &TrayApp::onSettings);
    
    auto logsAction = tray_menu_->addAction("Открыть логи");
    connect(logsAction, &QAction::triggered, this, &TrayApp::onOpenLogs);
    
    tray_menu_->addSeparator();
    
    auto exitAction = tray_menu_->addAction("Выход");
    connect(exitAction, &QAction::triggered, this, &TrayApp::onExit);
    
    tray_icon_ = std::make_unique<QSystemTrayIcon>();
    
    // Create simple icon (blue circle with T)
    QPixmap pixmap(64, 64);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setBrush(QColor(118, 75, 162));  // purple
    painter.setPen(Qt::NoPen);
    painter.drawEllipse(2, 2, 60, 60);
    painter.setPen(Qt::white);
    painter.setFont(QFont("Arial", 36, QFont::Bold));
    painter.drawText(pixmap.rect(), Qt::AlignCenter, "W");
    
    tray_icon_->setIcon(QIcon(pixmap));
    tray_icon_->setContextMenu(tray_menu_.get());
    tray_icon_->setToolTip("WzProxy");
    
    connect(tray_icon_.get(), &QSystemTrayIcon::activated,
            [this](QSystemTrayIcon::ActivationReason reason) {
                if (reason == QSystemTrayIcon::DoubleClick) {
                    onOpenInTelegram();
                }
            });
}

void TrayApp::show() {
    tray_icon_->show();
}

void TrayApp::startProxy() {
    Logger::info("Starting proxy thread...");
    
    std::thread proxy_thread([this]() {
        try {
            run_proxy(*config_);
        } catch (const std::exception& e) {
            Logger::error("Proxy thread error: %s", e.what());
        }
    });
    
    proxy_thread.detach();
}

void TrayApp::stopProxy() {
    Logger::info("Stopping proxy...");
    // TODO: Implement graceful shutdown
}

void TrayApp::onOpenInTelegram() {
    QString url = QString("tg://socks?server=%1&port=%2")
        .arg(QString::fromStdString(config_->host))
        .arg(config_->port);
    
    Logger::info("Opening Telegram with URL: %s", url.toStdString().c_str());
    
    if (!QDesktopServices::openUrl(QUrl(url))) {
        QMessageBox::information(nullptr, "WzProxy",
            QString("Не удалось открыть Telegram автоматически.\n\n"
                   "Скопируйте ссылку и отправьте её в Telegram:\n%1").arg(url));
    }
}

void TrayApp::onRestart() {
    Logger::info("Restarting proxy...");
    
    stopProxy();
    std::this_thread::sleep_for(std::chrono::milliseconds(500));
    startProxy();
    
    tray_icon_->showMessage("WzProxy", 
                           "Прокси перезапущен",
                           QSystemTrayIcon::Information, 2000);
}

void TrayApp::onSettings() {
    Logger::info("Opening settings...");
    
    SettingsDialog dialog(config_.get());
    if (dialog.exec() == QDialog::Accepted) {
        // Config was saved, offer restart
        onRestart();
    }
}

void TrayApp::onOpenLogs() {
    QString log_path = QString::fromStdString(get_log_path());
    Logger::info("Opening log file: %s", log_path.toStdString().c_str());
    
#ifdef _WIN32
    QProcess::startDetached("notepad.exe", {log_path});
#elif defined(__APPLE__)
    QProcess::startDetached("open", {"-t", log_path});
#else
    QProcess::startDetached("xdg-open", {log_path});
#endif
}

void TrayApp::onExit() {
    Logger::info("User requested exit");
    fprintf(stderr, "onExit() called!\n"); fflush(stderr);
    
    stopProxy();
    
    if (tray_icon_) {
        tray_icon_->hide();
    }
    
    QApplication::quit();
}

} // namespace tgproxy
