#include "settings_dialog.h"
#include "config.h"
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QFormLayout>
#include <QLabel>
#include <QPushButton>
#include <QMessageBox>
#include <QRegularExpression>

namespace tgproxy {

SettingsDialog::SettingsDialog(Config* config, QWidget* parent)
    : QDialog(parent)
    , config_(config)
{
    setWindowTitle("⚙️ WzProxy - Настройки");
    setModal(true);
    setMinimumWidth(500);
    
    setupUI();
    loadConfig();
}

void SettingsDialog::setupUI() {
    auto main_layout = new QVBoxLayout(this);
    main_layout->setSpacing(0);
    main_layout->setContentsMargins(0, 0, 0, 0);
    
    // Modern gradient header
    auto header_frame = new QFrame(this);
    header_frame->setStyleSheet(
        "QFrame {"
        "  background: qlineargradient(x1:0, y1:0, x2:1, y2:1, "
        "    stop:0 #667eea, stop:1 #764ba2);"
        "}"
    );
    auto header_layout = new QVBoxLayout(header_frame);
    header_layout->setContentsMargins(25, 20, 25, 20);
    
    auto title_label = new QLabel("⚙️ Настройки прокси", header_frame);
    title_label->setStyleSheet(
        "color: white; "
        "font-size: 16pt; "
        "font-weight: bold;"
    );
    header_layout->addWidget(title_label);
    
    main_layout->addWidget(header_frame);
    
    // Content area
    auto content_widget = new QWidget(this);
    auto content_layout = new QVBoxLayout(content_widget);
    content_layout->setContentsMargins(25, 20, 25, 20);
    content_layout->setSpacing(20);
    
    // Form layout with modern styling
    auto form_layout = new QFormLayout();
    form_layout->setSpacing(15);
    form_layout->setLabelAlignment(Qt::AlignRight | Qt::AlignVCenter);
    
    // Host
    host_edit_ = new QLineEdit(content_widget);
    host_edit_->setPlaceholderText("127.0.0.1");
    host_edit_->setStyleSheet(
        "QLineEdit {"
        "  padding: 8px 12px;"
        "  border: 2px solid #e0e0e0;"
        "  border-radius: 6px;"
        "  font-size: 10pt;"
        "  background: white;"
        "  color: #333;"
        "}"
        "QLineEdit:focus {"
        "  border: 2px solid #764ba2;"
        "}"
    );
    
    auto host_label = new QLabel("🌐 IP-адрес:", content_widget);
    host_label->setStyleSheet("font-weight: bold; color: #333;");
    form_layout->addRow(host_label, host_edit_);
    
    // Port
    port_spin_ = new QSpinBox(content_widget);
    port_spin_->setRange(1, 65535);
    port_spin_->setValue(1080);
    port_spin_->setStyleSheet(
        "QSpinBox {"
        "  padding: 8px 12px;"
        "  border: 2px solid #e0e0e0;"
        "  border-radius: 6px;"
        "  font-size: 10pt;"
        "  background: white;"
        "  color: #333;"
        "}"
        "QSpinBox:focus {"
        "  border: 2px solid #764ba2;"
        "}"
    );
    
    auto port_label = new QLabel("🔌 Порт:", content_widget);
    port_label->setStyleSheet("font-weight: bold; color: #333;");
    form_layout->addRow(port_label, port_spin_);
    
    content_layout->addLayout(form_layout);
    
    // DC mappings section
    auto dc_header = new QLabel("📡 Датацентры Telegram", content_widget);
    dc_header->setStyleSheet(
        "font-weight: bold; "
        "font-size: 11pt; "
        "color: #333; "
        "margin-top: 10px;"
    );
    content_layout->addWidget(dc_header);
    
    auto dc_info = new QLabel("Формат: DC:IP (по одному на строку)", content_widget);
    dc_info->setStyleSheet("color: #666; font-size: 9pt; margin-bottom: 5px;");
    content_layout->addWidget(dc_info);
    
    dc_text_ = new QTextEdit(content_widget);
    dc_text_->setMaximumHeight(130);
    dc_text_->setFont(QFont("Consolas", 10));
    dc_text_->setStyleSheet(
        "QTextEdit {"
        "  padding: 10px;"
        "  border: 2px solid #e0e0e0;"
        "  border-radius: 6px;"
        "  background: #f9f9f9;"
        "  color: #333;"
        "}"
        "QTextEdit:focus {"
        "  border: 2px solid #764ba2;"
        "  background: white;"
        "}"
    );
    content_layout->addWidget(dc_text_);
    
    // Verbose checkbox
    verbose_check_ = new QCheckBox("🔍 Подробное логирование (verbose)", content_widget);
    verbose_check_->setStyleSheet(
        "QCheckBox {"
        "  font-size: 10pt;"
        "  color: #333;"
        "  spacing: 8px;"
        "}"
        "QCheckBox::indicator {"
        "  width: 18px;"
        "  height: 18px;"
        "  border-radius: 4px;"
        "  border: 2px solid #764ba2;"
        "}"
        "QCheckBox::indicator:checked {"
        "  background-color: #764ba2;"
        "}"
    );
    content_layout->addWidget(verbose_check_);
    
    // Info box
    auto info_frame = new QFrame(content_widget);
    info_frame->setStyleSheet(
        "QFrame {"
        "  background: #fff4e6;"
        "  border-left: 4px solid #f59e0b;"
        "  border-radius: 4px;"
        "  padding: 10px;"
        "}"
    );
    auto info_layout = new QHBoxLayout(info_frame);
    info_layout->setContentsMargins(10, 10, 10, 10);
    
    auto info_label = new QLabel("ℹ️ Изменения вступят в силу после перезапуска прокси.", info_frame);
    info_label->setStyleSheet("color: #92400e; font-size: 9pt; border: none;");
    info_label->setWordWrap(true);
    info_layout->addWidget(info_label);
    
    content_layout->addWidget(info_frame);
    content_layout->addStretch();
    
    main_layout->addWidget(content_widget);
    
    // Buttons
    auto button_widget = new QWidget(this);
    button_widget->setStyleSheet("background: #f5f5f5; border-top: 1px solid #e0e0e0;");
    auto button_layout = new QHBoxLayout(button_widget);
    button_layout->setContentsMargins(25, 15, 25, 15);
    button_layout->addStretch();
    
    auto cancel_btn = new QPushButton("Отмена", button_widget);
    cancel_btn->setMinimumWidth(100);
    cancel_btn->setMinimumHeight(38);
    cancel_btn->setCursor(Qt::PointingHandCursor);
    cancel_btn->setStyleSheet(
        "QPushButton {"
        "  background: white;"
        "  color: #666;"
        "  border: 2px solid #e0e0e0;"
        "  border-radius: 6px;"
        "  padding: 8px 20px;"
        "  font-size: 10pt;"
        "  font-weight: bold;"
        "}"
        "QPushButton:hover {"
        "  background: #f5f5f5;"
        "  border-color: #ccc;"
        "}"
    );
    connect(cancel_btn, &QPushButton::clicked, this, &SettingsDialog::onCancel);
    button_layout->addWidget(cancel_btn);
    
    auto save_btn = new QPushButton("💾 Сохранить", button_widget);
    save_btn->setDefault(true);
    save_btn->setMinimumWidth(120);
    save_btn->setMinimumHeight(38);
    save_btn->setCursor(Qt::PointingHandCursor);
    save_btn->setStyleSheet(
        "QPushButton {"
        "  background: qlineargradient(x1:0, y1:0, x2:0, y2:1, "
        "    stop:0 #764ba2, stop:1 #667eea);"
        "  color: white;"
        "  border: none;"
        "  border-radius: 6px;"
        "  padding: 8px 20px;"
        "  font-size: 10pt;"
        "  font-weight: bold;"
        "}"
        "QPushButton:hover {"
        "  background: qlineargradient(x1:0, y1:0, x2:0, y2:1, "
        "    stop:0 #6a4391, stop:1 #5a6fd9);"
        "}"
    );
    connect(save_btn, &QPushButton::clicked, this, &SettingsDialog::onSave);
    button_layout->addWidget(save_btn);
    
    main_layout->addWidget(button_widget);
    
    // Window style
    setStyleSheet(
        "QDialog {"
        "  background-color: white;"
        "}"
    );
}

void SettingsDialog::loadConfig() {
    host_edit_->setText(QString::fromStdString(config_->host));
    port_spin_->setValue(config_->port);
    
    QString dc_text;
    for (const auto& entry : config_->dc_ip) {
        dc_text += QString::fromStdString(entry) + "\n";
    }
    dc_text_->setPlainText(dc_text.trimmed());
    
    verbose_check_->setChecked(config_->verbose);
}

bool SettingsDialog::validateAndSave() {
    // Validate host
    QString host = host_edit_->text().trimmed();
    QRegularExpression ip_regex("^\\d{1,3}\\.\\d{1,3}\\.\\d{1,3}\\.\\d{1,3}$");
    if (!ip_regex.match(host).hasMatch()) {
        QMessageBox::warning(this, "Ошибка", "Некорректный IP-адрес.");
        return false;
    }
    
    // Validate port
    int port = port_spin_->value();
    if (port < 1 || port > 65535) {
        QMessageBox::warning(this, "Ошибка", "Порт должен быть в диапазоне 1-65535.");
        return false;
    }
    
    // Validate DC mappings
    QString dc_text = dc_text_->toPlainText().trimmed();
    QStringList lines = dc_text.split('\n', Qt::SkipEmptyParts);
    
    std::vector<std::string> dc_ip;
    QRegularExpression dc_regex("^\\d+:\\d{1,3}\\.\\d{1,3}\\.\\d{1,3}\\.\\d{1,3}$");
    
    for (const QString& line : lines) {
        QString trimmed = line.trimmed();
        if (trimmed.isEmpty()) continue;
        
        if (!dc_regex.match(trimmed).hasMatch()) {
            QMessageBox::warning(this, "Ошибка", 
                QString("Некорректный формат DC маппинга:\n%1\n\nОжидается формат: DC:IP").arg(trimmed));
            return false;
        }
        
        dc_ip.push_back(trimmed.toStdString());
    }
    
    if (dc_ip.empty()) {
        QMessageBox::warning(this, "Ошибка", "Необходимо указать хотя бы один DC маппинг.");
        return false;
    }
    
    // Save config
    config_->host = host.toStdString();
    config_->port = port;
    config_->dc_ip = dc_ip;
    config_->verbose = verbose_check_->isChecked();
    
    if (!config_->save(get_config_path())) {
        QMessageBox::critical(this, "Ошибка", "Не удалось сохранить конфигурацию.");
        return false;
    }
    
    return true;
}

void SettingsDialog::onSave() {
    if (!validateAndSave()) {
        return;
    }
    
    auto reply = QMessageBox::question(this, "Перезапустить?",
        "Настройки сохранены.\n\nПерезапустить прокси сейчас?",
        QMessageBox::Yes | QMessageBox::No);
    
    if (reply == QMessageBox::Yes) {
        // Signal to restart proxy
        accept();
    } else {
        accept();
    }
}

void SettingsDialog::onCancel() {
    reject();
}

} // namespace tgproxy
