#pragma once

#include <QDialog>
#include <QLineEdit>
#include <QSpinBox>
#include <QTextEdit>
#include <QCheckBox>
#include <memory>

namespace tgproxy {

class Config;

class SettingsDialog : public QDialog {
    Q_OBJECT

public:
    explicit SettingsDialog(Config* config, QWidget* parent = nullptr);
    
private slots:
    void onSave();
    void onCancel();

private:
    void setupUI();
    void loadConfig();
    bool validateAndSave();
    
    Config* config_;
    
    QLineEdit* host_edit_;
    QSpinBox* port_spin_;
    QTextEdit* dc_text_;
    QCheckBox* verbose_check_;
};

} // namespace tgproxy
