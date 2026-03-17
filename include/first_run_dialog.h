#pragma once

#include <QDialog>
#include <QCheckBox>

namespace tgproxy {

class Config;

class FirstRunDialog : public QDialog {
    Q_OBJECT

public:
    FirstRunDialog(const Config* config, QWidget* parent = nullptr);
    
    bool shouldOpenInTelegram() const;

private:
    void setupUI();
    
    const Config* config_;
    QCheckBox* open_telegram_check_;
};

} // namespace tgproxy
