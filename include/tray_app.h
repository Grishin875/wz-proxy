#pragma once

#include <QSystemTrayIcon>
#include <QMenu>
#include <memory>

namespace tgproxy {

class Config;

class TrayApp : public QObject {
    Q_OBJECT

public:
    TrayApp(QObject* parent = nullptr);
    ~TrayApp();
    
    void show();

private slots:
    void onOpenInTelegram();
    void onRestart();
    void onSettings();
    void onOpenLogs();
    void onExit();

private:
    void createTrayIcon();
    void startProxy();
    void stopProxy();
    
    std::unique_ptr<QSystemTrayIcon> tray_icon_;
    std::unique_ptr<QMenu> tray_menu_;
    std::unique_ptr<Config> config_;
};

} // namespace tgproxy
