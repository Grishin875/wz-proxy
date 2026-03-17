#include "first_run_dialog.h"
#include "config.h"
#include <QVBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QFrame>

namespace tgproxy {

FirstRunDialog::FirstRunDialog(const Config* config, QWidget* parent)
    : QDialog(parent)
    , config_(config)
{
    setWindowTitle("🚀 WzProxy");
    setModal(true);
    setMinimumWidth(550);
    
    setupUI();
}

void FirstRunDialog::setupUI() {
    auto main_layout = new QVBoxLayout(this);
    main_layout->setSpacing(20);
    main_layout->setContentsMargins(0, 0, 0, 0);
    
    // Modern gradient header
    auto title_frame = new QFrame(this);
    title_frame->setStyleSheet(
        "QFrame {"
        "  background: qlineargradient(x1:0, y1:0, x2:1, y2:1, "
        "    stop:0 #667eea, stop:1 #764ba2);"
        "  border-radius: 0px;"
        "}"
    );
    auto title_layout = new QVBoxLayout(title_frame);
    title_layout->setContentsMargins(30, 25, 30, 25);
    title_layout->setSpacing(10);
    
    auto title_label = new QLabel("🚀 WzProxy - Telegram WebSocket Proxy", title_frame);
    title_label->setStyleSheet(
        "color: white; "
        "font-size: 18pt; "
        "font-weight: bold;"
    );
    title_layout->addWidget(title_label);
    
    auto subtitle_label = new QLabel("Прокси запущен и готов к работе", title_frame);
    subtitle_label->setStyleSheet(
        "color: rgba(255, 255, 255, 0.9); "
        "font-size: 11pt;"
    );
    title_layout->addWidget(subtitle_label);
    
    main_layout->addWidget(title_frame);
    
    // Content area with padding
    auto content_widget = new QWidget(this);
    auto content_layout = new QVBoxLayout(content_widget);
    content_layout->setContentsMargins(30, 20, 30, 20);
    content_layout->setSpacing(15);
    
    // Instructions with modern styling
    auto info_text = new QLabel(content_widget);
    info_text->setWordWrap(true);
    info_text->setTextFormat(Qt::RichText);
    
    QString tg_url = QString("tg://socks?server=%1&port=%2")
        .arg(QString::fromStdString(config_->host))
        .arg(config_->port);
    
    info_text->setText(QString(
        "<div style='line-height: 1.6;'>"
        "<p style='font-size: 11pt; font-weight: bold; color: #333; margin-bottom: 10px;'>"
        "📱 Как подключить Telegram Desktop:</p>"
        
        "<div style='background: #f3e7ff; padding: 15px; border-radius: 8px; margin: 10px 0;'>"
        "<p style='font-weight: bold; color: #764ba2; margin: 0 0 8px 0;'>⚡ Автоматически:</p>"
        "<p style='margin: 5px 0; color: #555;'>• ПКМ по иконке в трее → «Открыть в Telegram»</p>"
        "<p style='margin: 5px 0; color: #555;'>• Или нажмите: <a href='%1' style='color: #764ba2; text-decoration: none;'>Открыть прокси</a></p>"
        "</div>"
        
        "<div style='background: #fff4e6; padding: 15px; border-radius: 8px; margin: 10px 0;'>"
        "<p style='font-weight: bold; color: #f59e0b; margin: 0 0 8px 0;'>⚙️ Вручную:</p>"
        "<p style='margin: 5px 0; color: #555;'>1. Настройки → Продвинутые → Тип подключения</p>"
        "<p style='margin: 5px 0; color: #555;'>2. Выберите «Прокси» → SOCKS5</p>"
        "<p style='margin: 5px 0; color: #555;'>3. Введите: <b>%2:%3</b> (без логина/пароля)</p>"
        "</div>"
        "</div>"
    ).arg(tg_url)
     .arg(QString::fromStdString(config_->host))
     .arg(config_->port));
    
    info_text->setOpenExternalLinks(true);
    content_layout->addWidget(info_text);
    
    content_layout->addSpacing(10);
    
    // Checkbox with modern style
    open_telegram_check_ = new QCheckBox("✨ Открыть прокси в Telegram сейчас", content_widget);
    open_telegram_check_->setChecked(true);
    open_telegram_check_->setStyleSheet(
        "QCheckBox {"
        "  font-size: 11pt;"
        "  color: #333;"
        "  spacing: 8px;"
        "}"
        "QCheckBox::indicator {"
        "  width: 20px;"
        "  height: 20px;"
        "  border-radius: 4px;"
        "  border: 2px solid #764ba2;"
        "}"
        "QCheckBox::indicator:checked {"
        "  background-color: #764ba2;"
        "  image: url(data:image/svg+xml;base64,PHN2ZyB3aWR0aD0iMTYiIGhlaWdodD0iMTYiIHZpZXdCb3g9IjAgMCAxNiAxNiIgZmlsbD0ibm9uZSIgeG1sbnM9Imh0dHA6Ly93d3cudzMub3JnLzIwMDAvc3ZnIj48cGF0aCBkPSJNMTMuMzMzMyA0TDYgMTEuMzMzM0wyLjY2NjY3IDgiIHN0cm9rZT0id2hpdGUiIHN0cm9rZS13aWR0aD0iMiIgc3Ryb2tlLWxpbmVjYXA9InJvdW5kIiBzdHJva2UtbGluZWpvaW49InJvdW5kIi8+PC9zdmc+);"
        "}"
    );
    content_layout->addWidget(open_telegram_check_);
    
    content_layout->addSpacing(15);
    
    // Modern button
    auto button_layout = new QHBoxLayout();
    button_layout->addStretch();
    
    auto ok_btn = new QPushButton("🚀 Начать работу", content_widget);
    ok_btn->setDefault(true);
    ok_btn->setMinimumWidth(180);
    ok_btn->setMinimumHeight(45);
    ok_btn->setCursor(Qt::PointingHandCursor);
    ok_btn->setStyleSheet(
        "QPushButton {"
        "  background: qlineargradient(x1:0, y1:0, x2:0, y2:1, "
        "    stop:0 #764ba2, stop:1 #667eea);"
        "  color: white;"
        "  border: none;"
        "  border-radius: 8px;"
        "  padding: 12px 30px;"
        "  font-size: 13pt;"
        "  font-weight: bold;"
        "}"
        "QPushButton:hover {"
        "  background: qlineargradient(x1:0, y1:0, x2:0, y2:1, "
        "    stop:0 #6a4391, stop:1 #5a6fd9);"
        "}"
        "QPushButton:pressed {"
        "  background: qlineargradient(x1:0, y1:0, x2:0, y2:1, "
        "    stop:0 #5a3a7f, stop:1 #4a5fc7);"
        "}"
    );
    connect(ok_btn, &QPushButton::clicked, this, &QDialog::accept);
    button_layout->addWidget(ok_btn);
    button_layout->addStretch();
    
    content_layout->addLayout(button_layout);
    
    main_layout->addWidget(content_widget);
    
    // Set window style
    setStyleSheet(
        "QDialog {"
        "  background-color: white;"
        "}"
    );
}

bool FirstRunDialog::shouldOpenInTelegram() const {
    return open_telegram_check_->isChecked();
}

} // namespace tgproxy
