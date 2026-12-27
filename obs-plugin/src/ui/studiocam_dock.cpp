#include "studiocam_dock.hpp"
#include "../browser/browser_cam_server.hpp"
#include "../browser/mini_qr.hpp"
#include "../effects/studiocam_filter.hpp"
#include "../hub/camera_hub.hpp"
#include "../hub/tally_engine.hpp"
#include "../intercom/intercom_engine.hpp"

#include <QAudioDevice>
#include <QClipboard>
#include <QDesktopServices>
#include <QDialog>
#include <QGridLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QJsonObject>
#include <QMediaDevices>
#include <QPainter>
#include <QPixmap>
#include <QScrollArea>
#include <QTimer>
#include <QUrl>
#include <obs.h>
#include <obs-frontend-api.h>
#include <algorithm>

namespace studiocam {

namespace {

QFrame* makeSectionCard(const QString& title, QWidget* parent, QVBoxLayout*& out_layout) {
    auto* card = new QFrame(parent);
    card->setObjectName("StudioCard");
    card->setStyleSheet(
        "#StudioCard { background: #121722; border: 1px solid #242E42; border-radius: 8px; }"
    );
    out_layout = new QVBoxLayout(card);
    out_layout->setContentsMargins(10, 9, 10, 10);
    out_layout->setSpacing(6);

    auto* hdr = new QLabel(title, card);
    hdr->setStyleSheet("color: #64748B; font-size: 10px; font-weight: 800; letter-spacing: 0.9px; background: transparent;");
    out_layout->addWidget(hdr);
    return card;
}

} // namespace

QString StudioCamDock::detectPrimaryLanIp() {
    const QStringList ips = BrowserCamServer::lan_ipv4s();
    return ips.value(1, ips.first());
}

// Links carry the PIN after '#', so opening or scanning them needs no typing
static QString pin_fragment() {
    return "#pin=" + QString::fromUtf8(QUrl::toPercentEncoding(
        QString::fromStdString(CameraHub::instance().director_pin())));
}

StudioCamDock::StudioCamDock(QWidget* parent) : QWidget(parent) {
    setMinimumWidth(330);
    setStyleSheet(
        "QWidget { background: #090C12; color: #E2E8F0; font-size: 12px; font-family: 'Inter', 'Segoe UI', sans-serif; }"
        "QComboBox, QLineEdit { background: #070A0F; border: 1px solid #263145; border-radius: 6px; padding: 5px 8px; color: #F8FAFC; }"
        "QComboBox:focus, QLineEdit:focus { border-color: #38BDF8; }"
        "QPushButton { background: #1A2233; border: 1px solid #2E3B52; border-radius: 6px; padding: 6px 10px; color: #F8FAFC; font-weight: 700; }"
        "QPushButton:hover { border-color: #38BDF8; background: #222C42; }"
        "QCheckBox { spacing: 6px; color: #CBD5E1; background: transparent; }"
        "QSlider::groove:horizontal { height: 5px; background: #070A0F; border-radius: 2px; border: 1px solid #1E293B; }"
        "QSlider::handle:horizontal { width: 13px; height: 13px; margin: -5px 0; border-radius: 6px; background: #FACC15; border: 1px solid #090C12; }"
        "QScrollBar:vertical { width: 7px; background: #090C12; margin: 0; }"
        "QScrollBar::handle:vertical { background: #263145; border-radius: 3px; min-height: 24px; }"
        "QScrollBar::handle:vertical:hover { background: #38BDF8; }"
        "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }"
    );

    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(8, 8, 8, 8);
    outer->setSpacing(7);

    // 0. StudioCam Pro Broadcast Brand Header
    auto* brand_bar = new QFrame(this);
    brand_bar->setObjectName("BrandBar");
    brand_bar->setStyleSheet(
        "#BrandBar { background: qlineargradient(x1:0,y1:0,x2:1,y2:0, stop:0 #111827, stop:1 #0F172A); "
        "border: 1px solid #263145; border-radius: 8px; }"
    );
    auto* brand_row = new QHBoxLayout(brand_bar);
    brand_row->setContentsMargins(10, 7, 10, 7);
    brand_row->setSpacing(6);

    auto* brand_dot = new QLabel(brand_bar);
    brand_dot->setFixedSize(8, 8);
    brand_dot->setStyleSheet("background: #EF4444; border-radius: 4px; border: none;");
    auto* brand_title = new QLabel("STUDIOCAM", brand_bar);
    brand_title->setStyleSheet("color: #F8FAFC; font-size: 13px; font-weight: 900; letter-spacing: 1px; background: transparent;");
    auto* pro_tag = new QLabel("OBS PRO", brand_bar);
    pro_tag->setStyleSheet("background: #1D4ED8; color: #DBEAFE; border-radius: 4px; padding: 1px 6px; font-size: 9px; font-weight: 800;");

    host_badge_ = new QLabel(QString("LAN %1:47471").arg(detectPrimaryLanIp()), brand_bar);
    host_badge_->setStyleSheet("color: #38BDF8; font-size: 10px; font-weight: 700; font-family: monospace; background: transparent;");

    cam_count_badge_ = new QLabel("0 CAMS", brand_bar);
    cam_count_badge_->setStyleSheet("background: #1E293B; color: #94A3B8; border-radius: 9px; padding: 2px 7px; font-size: 10px; font-weight: 800;");

    brand_row->addWidget(brand_dot);
    brand_row->addWidget(brand_title);
    brand_row->addWidget(pro_tag);
    brand_row->addStretch();
    brand_row->addWidget(host_badge_);
    brand_row->addWidget(cam_count_badge_);
    outer->addWidget(brand_bar);

    // 1. Live Broadcast Tally Header + Studio Mode CUT/TRANSITION
    auto* tally_row = new QHBoxLayout();
    tally_row->setSpacing(6);
    tally_banner_ = new QLabel("STANDBY • PGM: --", this);
    tally_banner_->setAlignment(Qt::AlignCenter);
    tally_banner_->setWordWrap(true);
    tally_banner_->setStyleSheet(
        "background: #161E2E; color: #F8FAFC; font-weight: 800; font-size: 11px; "
        "padding: 7px; border-radius: 7px; border: 1px solid #2A354B;"
    );

    transition_btn_ = new QPushButton("CUT / TRANS", this);
    transition_btn_->setVisible(false);
    transition_btn_->setFixedWidth(88);
    transition_btn_->setStyleSheet("background: #DC2626; border-color: #F87171; color: #FFFFFF; padding: 7px 6px; font-size: 11px; font-weight: 800;");
    connect(transition_btn_, &QPushButton::clicked, this, &StudioCamDock::onTransitionClicked);

    tally_row->addWidget(tally_banner_, 1);
    tally_row->addWidget(transition_btn_);
    outer->addLayout(tally_row);

    // 2. Alert Strip
    alert_frame_ = new QFrame(this);
    alert_frame_->setVisible(false);
    auto* alert_row = new QHBoxLayout(alert_frame_);
    alert_row->setContentsMargins(10, 6, 8, 6);
    alert_row->setSpacing(6);
    alert_label_ = new QLabel(alert_frame_);
    alert_label_->setWordWrap(true);
    alert_label_->setStyleSheet("background: transparent; font-weight: 700;");
    alert_dismiss_btn_ = new QPushButton("x", alert_frame_);
    alert_dismiss_btn_->setFixedSize(20, 20);
    alert_dismiss_btn_->setToolTip("Dismiss alert");
    alert_dismiss_btn_->setStyleSheet("background: rgba(0,0,0,0.3); border: none; border-radius: 10px; padding: 0; font-size: 11px;");
    connect(alert_dismiss_btn_, &QPushButton::clicked, this, [this]() { alert_frame_->setVisible(false); });
    alert_row->addWidget(alert_label_, 1);
    alert_row->addWidget(alert_dismiss_btn_);
    outer->addWidget(alert_frame_);

    // 3. Scrollable Main Console
    auto* scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setFrameShape(QFrame::NoFrame);
    auto* body = new QWidget(scroll);
    auto* body_layout = new QVBoxLayout(body);
    body_layout->setContentsMargins(0, 0, 4, 0);
    body_layout->setSpacing(9);

    // --- Section A: Connected Cameras & Security Pairing PIN ---
    QVBoxLayout* cam_sec_layout = nullptr;
    auto* cam_sec = makeSectionCard("CONNECTED CAMERAS & BROWSER HUB (:47474 / :47475)", body, cam_sec_layout);

    auto* pin_row = new QHBoxLayout();
    pin_row->setSpacing(5);
    auto* pin_lbl = new QLabel("Pairing PIN:", cam_sec);
    pin_lbl->setStyleSheet("color: #94A3B8; font-size: 11px; font-weight: 700; background: transparent;");
    pin_edit_ = new QLineEdit(QString::fromStdString(CameraHub::instance().director_pin()), cam_sec);
    pin_edit_->setMaxLength(12);
    pin_edit_->setPlaceholderText("6-digit PIN");
    pin_edit_->setStyleSheet("background: #070A0F; border: 1px solid #334155; border-radius: 5px; padding: 3px 7px; color: #FACC15; font-family: monospace; font-weight: 800;");

    auto* pin_set_btn = new QPushButton("Set PIN", cam_sec);
    pin_set_btn->setStyleSheet("padding: 4px 8px; font-size: 10px;");
    connect(pin_set_btn, &QPushButton::clicked, this, [this]() {
        QString next = pin_edit_->text().trimmed();
        if (next.length() < 4) {
            showAlert(AlertSeverity::Warning, "Pairing PIN must be at least 4 characters.");
            return;
        }
        CameraHub::instance().set_director_pin(next.toStdString());
        showAlert(AlertSeverity::Success, QString("Updated StudioCam Pairing PIN to %1").arg(next));
    });
    auto* pin_copy_btn = new QPushButton("Copy", cam_sec);
    pin_copy_btn->setStyleSheet("padding: 4px 8px; font-size: 10px;");
    connect(pin_copy_btn, &QPushButton::clicked, this, [this]() {
        if (QClipboard* cb = QGuiApplication::clipboard()) {
            cb->setText(pin_edit_->text());
        }
        showAlert(AlertSeverity::Info, QString("Copied Pairing PIN (%1) to clipboard").arg(pin_edit_->text()));
    });
    auto* pin_regen_btn = new QPushButton("New", cam_sec);
    pin_regen_btn->setStyleSheet("padding: 4px 8px; font-size: 10px;");
    pin_regen_btn->setToolTip("Generate new random 6-digit Pairing PIN");
    connect(pin_regen_btn, &QPushButton::clicked, this, [this]() {
        QString next = QString::fromStdString(CameraHub::instance().regenerate_director_pin());
        pin_edit_->setText(next);
        showAlert(AlertSeverity::Warning, QString("Generated new Pairing PIN: %1 (update phones to reconnect)").arg(next));
    });

    pin_row->addWidget(pin_lbl);
    pin_row->addWidget(pin_edit_, 1);
    pin_row->addWidget(pin_set_btn);
    pin_row->addWidget(pin_copy_btn);
    pin_row->addWidget(pin_regen_btn);
    cam_sec_layout->addLayout(pin_row);

    auto showQrPopup = [this](const QString& title, const QString& path) {
        if (!BrowserCamServer::instance().has_tls()) {
            showAlert(AlertSeverity::Warning, "Phones need HTTPS for the camera, and it could not start. Is 'openssl' installed? See the OBS log.");
            return;
        }
        const QString url = BrowserCamServer::instance().lan_url(path) + pin_fragment();
        const QrMatrix qr = encode_qr_l(url.toStdString());
        if (qr.size <= 0) {
            showAlert(AlertSeverity::Warning, "Could not encode QR for URL: " + url);
            return;
        }
        auto* dlg = new QDialog(this);
        dlg->setAttribute(Qt::WA_DeleteOnClose);
        dlg->setWindowTitle(title);
        dlg->setStyleSheet("background: #0B101B; color: #F8FAFC;");
        auto* v = new QVBoxLayout(dlg);
        v->setContentsMargins(16, 16, 16, 16);
        v->setSpacing(10);

        const int scale = 7;
        const int quiet = 3;
        const int px = (qr.size + quiet * 2) * scale;
        QPixmap pm(px, px);
        pm.fill(Qt::white);
        QPainter p(&pm);
        p.setPen(Qt::NoPen);
        p.setBrush(Qt::black);
        for (int y = 0; y < qr.size; ++y) {
            for (int x = 0; x < qr.size; ++x) {
                if (qr.get(x, y)) p.drawRect((x + quiet) * scale, (y + quiet) * scale, scale, scale);
            }
        }
        auto* img_lbl = new QLabel(dlg);
        img_lbl->setPixmap(pm);
        img_lbl->setAlignment(Qt::AlignCenter);
        auto* url_lbl = new QLabel(QString("%1\n\nThe page shows the one-time setup for new phones.").arg(url), dlg);
        url_lbl->setWordWrap(true);
        url_lbl->setTextInteractionFlags(Qt::TextSelectableByMouse);
        url_lbl->setStyleSheet("color: #38BDF8; font-family: monospace; font-size: 11px;");

        auto* dlg_btns = new QHBoxLayout();
        auto* dlg_copy = new QPushButton("Copy URL", dlg);
        dlg_copy->setStyleSheet("background: #1D4ED8; border: 1px solid #3B82F6; border-radius: 6px; padding: 6px 12px; color: #FFFFFF; font-weight: 700;");
        connect(dlg_copy, &QPushButton::clicked, dlg, [url]() {
            if (QClipboard* cb = QGuiApplication::clipboard()) cb->setText(url);
        });
        auto* dlg_close = new QPushButton("Close", dlg);
        dlg_close->setStyleSheet("background: #1A2233; border: 1px solid #2E3B52; border-radius: 6px; padding: 6px 12px; color: #F8FAFC; font-weight: 700;");
        connect(dlg_close, &QPushButton::clicked, dlg, &QDialog::close);
        dlg_btns->addWidget(dlg_copy, 1);
        dlg_btns->addWidget(dlg_close);

        v->addWidget(img_lbl);
        v->addWidget(url_lbl);
        v->addLayout(dlg_btns);
        dlg->show();
    };

    auto* web_box = new QFrame(cam_sec);
    web_box->setObjectName("WebLinkBox");
    web_box->setStyleSheet("#WebLinkBox { background: #0B101A; border: 1px solid #1E293B; border-radius: 6px; }");
    auto* web_col = new QVBoxLayout(web_box);
    web_col->setContentsMargins(8, 6, 8, 6);
    web_col->setSpacing(4);

    const QString web_url = BrowserCamServer::instance().lan_url("");
    browser_url_lbl_ = new QLabel(QString("%1  |  localhost:%2").arg(web_url).arg(BrowserCamServer::instance().http_port()), web_box);
    browser_url_lbl_->setWordWrap(true);
    browser_url_lbl_->setStyleSheet("color: #38BDF8; font-size: 10px; font-family: monospace; font-weight: 700; background: transparent;");
    browser_url_lbl_->setTextInteractionFlags(Qt::TextSelectableByMouse);

    auto* web_row = new QHBoxLayout();
    web_row->setSpacing(5);
    auto* web_tag = new QLabel("Camera URL", web_box);
    web_tag->setStyleSheet("color: #94A3B8; font-size: 10px; font-weight: 700; background: transparent;");
    auto* web_copy_btn = new QPushButton("Copy", web_box);
    web_copy_btn->setStyleSheet("padding: 3px 9px; font-size: 10px;");
    connect(web_copy_btn, &QPushButton::clicked, this, [this]() {
        const QString u = BrowserCamServer::instance().lan_url();
        if (QClipboard* cb = QGuiApplication::clipboard()) cb->setText(u + pin_fragment());
        showAlert(AlertSeverity::Info, QString("Copied Browser Camera URL: %1").arg(u));
    });
    auto* web_open_btn = new QPushButton("Open", web_box);
    web_open_btn->setStyleSheet("padding: 3px 9px; font-size: 10px;");
    web_open_btn->setToolTip("Open Browser Camera locally");
    connect(web_open_btn, &QPushButton::clicked, this, []() {
        QDesktopServices::openUrl(QUrl(QString("http://localhost:%1/").arg(BrowserCamServer::instance().http_port()) + pin_fragment()));
    });
    auto* web_qr_btn = new QPushButton("QR", web_box);
    web_qr_btn->setStyleSheet("padding: 3px 9px; font-size: 10px; background: #1D4ED8; border-color: #3B82F6;");
    web_qr_btn->setToolTip("Show scannable QR code for iPhone Safari / Android Chrome");
    connect(web_qr_btn, &QPushButton::clicked, this, [showQrPopup]() {
        showQrPopup("Scan to Open Browser Camera", "/");
    });
    web_row->addWidget(web_tag, 1);
    web_row->addWidget(web_open_btn);
    web_row->addWidget(web_copy_btn);
    web_row->addWidget(web_qr_btn);
    web_col->addWidget(browser_url_lbl_);
    web_col->addLayout(web_row);
    cam_sec_layout->addWidget(web_box);

    auto* ctrl_box = new QFrame(cam_sec);
    ctrl_box->setObjectName("CtrlLinkBox");
    ctrl_box->setStyleSheet("#CtrlLinkBox { background: #0B101A; border: 1px solid #1E293B; border-radius: 6px; }");
    auto* ctrl_col = new QVBoxLayout(ctrl_box);
    ctrl_col->setContentsMargins(8, 6, 8, 6);
    ctrl_col->setSpacing(4);

    auto* ctrl_lbl = new QLabel(QString("http://localhost:%1/controller").arg(BrowserCamServer::instance().http_port()), ctrl_box);
    ctrl_lbl->setWordWrap(true);
    ctrl_lbl->setStyleSheet("color: #A7F3D0; font-size: 10px; font-family: monospace; font-weight: 700; background: transparent;");
    ctrl_lbl->setTextInteractionFlags(Qt::TextSelectableByMouse);

    auto* ctrl_row = new QHBoxLayout();
    ctrl_row->setSpacing(5);
    auto* ctrl_tag = new QLabel("Controller URL", ctrl_box);
    ctrl_tag->setStyleSheet("color: #94A3B8; font-size: 10px; font-weight: 700; background: transparent;");
    auto* ctrl_copy_btn = new QPushButton("Copy", ctrl_box);
    ctrl_copy_btn->setStyleSheet("padding: 3px 9px; font-size: 10px;");
    connect(ctrl_copy_btn, &QPushButton::clicked, this, [this]() {
        const QString u = BrowserCamServer::instance().lan_url("/controller");
        if (QClipboard* cb = QGuiApplication::clipboard()) cb->setText(u + pin_fragment());
        showAlert(AlertSeverity::Info, QString("Copied Browser Controller URL: %1").arg(u));
    });
    auto* ctrl_open_btn = new QPushButton("Open", ctrl_box);
    ctrl_open_btn->setStyleSheet("padding: 3px 9px; font-size: 10px; background: #065F46; border-color: #10B981;");
    ctrl_open_btn->setToolTip("Open Browser Controller locally");
    connect(ctrl_open_btn, &QPushButton::clicked, this, []() {
        QDesktopServices::openUrl(QUrl(QString("http://localhost:%1/controller").arg(BrowserCamServer::instance().http_port()) + pin_fragment()));
    });
    auto* ctrl_qr_btn = new QPushButton("QR", ctrl_box);
    ctrl_qr_btn->setStyleSheet("padding: 3px 9px; font-size: 10px;");
    connect(ctrl_qr_btn, &QPushButton::clicked, this, [showQrPopup]() {
        showQrPopup("Scan to Open Browser Controller", "/controller");
    });
    ctrl_row->addWidget(ctrl_tag, 1);
    ctrl_row->addWidget(ctrl_open_btn);
    ctrl_row->addWidget(ctrl_copy_btn);
    ctrl_row->addWidget(ctrl_qr_btn);
    ctrl_col->addWidget(ctrl_lbl);
    ctrl_col->addLayout(ctrl_row);
    cam_sec_layout->addWidget(ctrl_box);

    cards_layout_ = new QVBoxLayout();
    cards_layout_->setSpacing(6);
    cam_sec_layout->addLayout(cards_layout_);

    auto* cam_actions = new QHBoxLayout();
    add_scene_btn_ = new QPushButton("+ Add Source to Scene", cam_sec);
    add_scene_btn_->setStyleSheet("background: #1D4ED8; border-color: #3B82F6;");
    connect(add_scene_btn_, &QPushButton::clicked, this, &StudioCamDock::onAddToSceneClicked);

    ping_alert_btn_ = new QPushButton("Alert Phone", cam_sec);
    ping_alert_btn_->setStyleSheet("background: #B45309; border-color: #F59E0B;");
    connect(ping_alert_btn_, &QPushButton::clicked, this, &StudioCamDock::onAlertCamClicked);

    cam_actions->addWidget(add_scene_btn_, 1);
    cam_actions->addWidget(ping_alert_btn_);
    cam_sec_layout->addLayout(cam_actions);
    body_layout->addWidget(cam_sec);

    // --- Section B: Built-In OBS Director Mic & Cues ---
    QVBoxLayout* icom_layout = nullptr;
    auto* icom_card = makeSectionCard("DIRECTOR INTERCOM & VISUAL CUES (ISOLATED IFB)", body, icom_layout);

    auto* dev_grid = new QGridLayout();
    dev_grid->setSpacing(5);

    mic_combo_ = new QComboBox(icom_card);
    connect(mic_combo_, &QComboBox::currentIndexChanged, this, [this](int idx) {
        if (idx >= 0) {
            IntercomEngine::instance().set_input_device(mic_combo_->itemData(idx).value<QAudioDevice>());
            CameraHub::instance().set_audio_prefs(
                mic_combo_->currentText().toStdString(),
                headset_combo_->currentText().toStdString(),
                gain_slider_ ? gain_slider_->value() : 12,
                gate_slider_ ? gate_slider_->value() : 8);
        }
    });

    auto* refresh_audio_btn = new QPushButton("Refresh", icom_card);
    refresh_audio_btn->setStyleSheet("padding: 4px 8px; font-size: 10px;");
    refresh_audio_btn->setToolTip("Refresh Microphones & Headsets");
    connect(refresh_audio_btn, &QPushButton::clicked, this, &StudioCamDock::onRefreshAudioClicked);

    headset_combo_ = new QComboBox(icom_card);
    connect(headset_combo_, &QComboBox::currentIndexChanged, this, [this](int idx) {
        if (idx >= 0) {
            IntercomEngine::instance().set_output_device(headset_combo_->itemData(idx).value<QAudioDevice>());
            CameraHub::instance().set_audio_prefs(
                mic_combo_->currentText().toStdString(),
                headset_combo_->currentText().toStdString(),
                gain_slider_ ? gain_slider_->value() : 12,
                gate_slider_ ? gate_slider_->value() : 8);
        }
    });

    target_combo_ = new QComboBox(icom_card);
    target_combo_->addItem("ALL CAMERAS", 0);

    onRefreshAudioClicked();

    dev_grid->addWidget(new QLabel("Mic:"), 0, 0);
    dev_grid->addWidget(mic_combo_, 0, 1);
    dev_grid->addWidget(refresh_audio_btn, 0, 2);
    dev_grid->addWidget(new QLabel("Ear:"), 1, 0);
    dev_grid->addWidget(headset_combo_, 1, 1, 1, 2);
    dev_grid->addWidget(new QLabel("Talk To:"), 2, 0);
    dev_grid->addWidget(target_combo_, 2, 1, 1, 2);
    dev_grid->setColumnStretch(1, 1);
    icom_layout->addLayout(dev_grid);

    // Gain + Noise Gate sliders (persisted via CameraHub config)
    const int init_gain = std::clamp(CameraHub::instance().pref_gain_x10(), 5, 30);
    const int init_gate = std::clamp(CameraHub::instance().pref_gate_x1000(), 0, 60);
    IntercomEngine::instance().set_input_gain(init_gain / 10.0f);
    IntercomEngine::instance().set_noise_gate(init_gate / 1000.0f);

    auto* audio_tune = new QGridLayout();
    audio_tune->setSpacing(4);
    gain_slider_ = new QSlider(Qt::Horizontal, icom_card);
    gain_slider_->setRange(5, 30);
    gain_slider_->setValue(init_gain);
    gain_val_lbl_ = new QLabel(QString("%1x").arg(init_gain / 10.0, 0, 'f', 1), icom_card);
    connect(gain_slider_, &QSlider::valueChanged, this, [this](int v) {
        float g = v / 10.0f;
        gain_val_lbl_->setText(QString("%1x").arg(g, 0, 'f', 1));
        IntercomEngine::instance().set_input_gain(g);
    });
    connect(gain_slider_, &QSlider::sliderReleased, this, [this]() {
        CameraHub::instance().set_audio_prefs(
            mic_combo_->currentText().toStdString(),
            headset_combo_->currentText().toStdString(),
            gain_slider_->value(),
            gate_slider_->value());
    });

    gate_slider_ = new QSlider(Qt::Horizontal, icom_card);
    gate_slider_->setRange(0, 60);
    gate_slider_->setValue(init_gate);
    gate_val_lbl_ = new QLabel(init_gate == 0 ? "Off" : QString("%1%").arg(init_gate / 10.0, 0, 'f', 1), icom_card);
    connect(gate_slider_, &QSlider::valueChanged, this, [this](int v) {
        float thr = v / 1000.0f;
        gate_val_lbl_->setText(v == 0 ? "Off" : QString("%1%").arg(v / 10.0, 0, 'f', 1));
        IntercomEngine::instance().set_noise_gate(thr);
    });
    connect(gate_slider_, &QSlider::sliderReleased, this, [this]() {
        CameraHub::instance().set_audio_prefs(
            mic_combo_->currentText().toStdString(),
            headset_combo_->currentText().toStdString(),
            gain_slider_->value(),
            gate_slider_->value());
    });

    audio_tune->addWidget(new QLabel("Gain:"), 0, 0);
    audio_tune->addWidget(gain_slider_, 0, 1);
    audio_tune->addWidget(gain_val_lbl_, 0, 2);
    audio_tune->addWidget(new QLabel("Gate:"), 1, 0);
    audio_tune->addWidget(gate_slider_, 1, 1);
    audio_tune->addWidget(gate_val_lbl_, 1, 2);
    audio_tune->setColumnStretch(1, 1);
    icom_layout->addLayout(audio_tune);

    // Live TX Mic VU Meter
    tx_meter_ = new QProgressBar(icom_card);
    tx_meter_->setRange(0, 100);
    tx_meter_->setValue(0);
    tx_meter_->setTextVisible(false);
    tx_meter_->setFixedHeight(8);
    tx_meter_->setStyleSheet(
        "QProgressBar { background: #070A0F; border: 1px solid #242E42; border-radius: 4px; }"
        "QProgressBar::chunk { background: qlineargradient(x1:0,y1:0,x2:1,y2:0, stop:0 #10B981, stop:0.7 #F59E0B, stop:1 #EF4444); border-radius: 3px; }"
    );
    icom_layout->addWidget(tx_meter_);

    auto* ptt_row = new QHBoxLayout();
    ptt_btn_ = new QPushButton("HOLD TO TALK (PTT)", icom_card);
    ptt_btn_->setStyleSheet("background: #D97706; border-color: #FBBF24; padding: 10px; font-weight: 800;");
    connect(ptt_btn_, &QPushButton::pressed, this, &StudioCamDock::onPttPressed);
    connect(ptt_btn_, &QPushButton::released, this, &StudioCamDock::onPttReleased);

    latch_btn_ = new QPushButton("Latch", icom_card);
    latch_btn_->setCheckable(true);
    latch_btn_->setFixedWidth(58);
    connect(latch_btn_, &QPushButton::toggled, this, &StudioCamDock::onLatchToggled);

    ptt_row->addWidget(ptt_btn_, 1);
    ptt_row->addWidget(latch_btn_);
    icom_layout->addLayout(ptt_row);

    // Quick Visual Cue Chips
    auto* cue_grid = new QGridLayout();
    cue_grid->setSpacing(4);
    const QStringList cues = {"ZOOM IN", "WIDER", "PAN L", "PAN R", "HOLD", "FOCUS", "STANDBY", "GOING LIVE"};
    for (int i = 0; i < cues.size(); ++i) {
        const QString c = cues[i];
        auto* b = new QPushButton(c, icom_card);
        b->setStyleSheet("padding: 5px; font-size: 10px;");
        connect(b, &QPushButton::clicked, this, [this, c]() { onCueClicked(c); });
        cue_grid->addWidget(b, i / 4, i % 4);
    }
    icom_layout->addLayout(cue_grid);

    // Custom Typed Visual Cue
    auto* custom_cue_row = new QHBoxLayout();
    custom_cue_row->setSpacing(5);
    custom_cue_edit_ = new QLineEdit(icom_card);
    custom_cue_edit_->setPlaceholderText("Type silent instruction (e.g. Tilt down slightly)...");
    connect(custom_cue_edit_, &QLineEdit::returnPressed, this, &StudioCamDock::onCustomCueSend);
    auto* send_cue_btn = new QPushButton("Send Cue", icom_card);
    send_cue_btn->setStyleSheet("background: #0369A1; border-color: #38BDF8; padding: 5px 10px;");
    connect(send_cue_btn, &QPushButton::clicked, this, &StudioCamDock::onCustomCueSend);
    custom_cue_row->addWidget(custom_cue_edit_, 1);
    custom_cue_row->addWidget(send_cue_btn);
    icom_layout->addLayout(custom_cue_row);

    rx_label_ = new QLabel("Isolated Opus IFB active on UDP :47472 • Hotkey supported", icom_card);
    rx_label_->setStyleSheet("color: #64748B; font-size: 10px; background: transparent;");
    icom_layout->addWidget(rx_label_);
    body_layout->addWidget(icom_card);

    // --- Section C: Pro Camera & PTZ Controls ---
    QVBoxLayout* ctrl_layout = nullptr;
    auto* ctrl_card = makeSectionCard("REMOTE CAMERA & GPU PTZ CONTROLS", body, ctrl_layout);
    auto* grid = new QGridLayout();
    grid->setSpacing(6);

    lens_combo_ = new QComboBox(ctrl_card);
    lens_combo_->addItems({"wide", "ultra_wide", "telephoto"});

    iso_slider_ = new QSlider(Qt::Horizontal, ctrl_card);
    iso_slider_->setRange(100, 3200);
    iso_slider_->setValue(400);
    iso_val_lbl_ = new QLabel("400", ctrl_card);
    connect(iso_slider_, &QSlider::valueChanged, this, [this](int v) { iso_val_lbl_->setText(QString::number(v)); });

    wb_slider_ = new QSlider(Qt::Horizontal, ctrl_card);
    wb_slider_->setRange(2800, 7500);
    wb_slider_->setValue(4800);
    wb_val_lbl_ = new QLabel("4800K", ctrl_card);
    connect(wb_slider_, &QSlider::valueChanged, this, [this](int v) { wb_val_lbl_->setText(QString("%1K").arg(v)); });

    focus_slider_ = new QSlider(Qt::Horizontal, ctrl_card);
    focus_slider_->setRange(0, 100);
    focus_slider_->setValue(50);
    focus_val_lbl_ = new QLabel("50%", ctrl_card);
    connect(focus_slider_, &QSlider::valueChanged, this, [this](int v) { focus_val_lbl_->setText(QString("%1%").arg(v)); });

    zoom_slider_ = new QSlider(Qt::Horizontal, ctrl_card);
    zoom_slider_->setRange(10, 40);
    zoom_slider_->setValue(10);
    zoom_val_lbl_ = new QLabel("1.0x", ctrl_card);
    connect(zoom_slider_, &QSlider::valueChanged, this, [this](int v) {
        zoom_val_lbl_->setText(QString("%1x").arg(v / 10.0, 0, 'f', 1));
    });

    auto_frame_cb_ = new QCheckBox("OBS Auto-Frame Face (GPU PTZ)", ctrl_card);

    grid->addWidget(new QLabel("Lens:"), 0, 0);
    grid->addWidget(lens_combo_, 0, 1, 1, 2);
    grid->addWidget(new QLabel("ISO:"), 1, 0);
    grid->addWidget(iso_slider_, 1, 1);
    grid->addWidget(iso_val_lbl_, 1, 2);
    grid->addWidget(new QLabel("WB:"), 2, 0);
    grid->addWidget(wb_slider_, 2, 1);
    grid->addWidget(wb_val_lbl_, 2, 2);
    grid->addWidget(new QLabel("Focus:"), 3, 0);
    grid->addWidget(focus_slider_, 3, 1);
    grid->addWidget(focus_val_lbl_, 3, 2);
    grid->addWidget(new QLabel("Zoom:"), 4, 0);
    grid->addWidget(zoom_slider_, 4, 1);
    grid->addWidget(zoom_val_lbl_, 4, 2);
    grid->setColumnStretch(1, 1);
    ctrl_layout->addLayout(grid);
    ctrl_layout->addWidget(auto_frame_cb_);

    auto* ctrl_btns = new QHBoxLayout();
    auto* apply_btn = new QPushButton("Apply to Camera", ctrl_card);
    apply_btn->setStyleSheet("background: #0F766E; border-color: #14B8A6;");
    connect(apply_btn, &QPushButton::clicked, this, &StudioCamDock::onApplyControlsClicked);
    auto* reset_btn = new QPushButton("Reset Auto", ctrl_card);
    connect(reset_btn, &QPushButton::clicked, this, &StudioCamDock::onResetAutoClicked);
    ctrl_btns->addWidget(apply_btn, 1);
    ctrl_btns->addWidget(reset_btn);
    ctrl_layout->addLayout(ctrl_btns);
    body_layout->addWidget(ctrl_card);

    // --- Section D: Selectable Scene Changer & Pause Policy ---
    QVBoxLayout* custom_layout = nullptr;
    auto* custom_card = makeSectionCard("SELECTABLE SCENE CHANGER & PAUSE POLICY", body, custom_layout);

    auto* add_row = new QGridLayout();
    add_row->setSpacing(5);
    custom_scene_combo_ = new QComboBox(custom_card);
    custom_label_edit_ = new QLineEdit(custom_card);
    custom_label_edit_->setPlaceholderText("Custom Button Label (e.g. MAIN)");
    custom_mode_combo_ = new QComboBox(custom_card);
    custom_mode_combo_->addItem("Switch / Cut Live", "program_or_cut");
    custom_mode_combo_->addItem("Preview Only", "preview_only");
    auto* add_sc_btn = new QPushButton("+ Add", custom_card);
    add_sc_btn->setStyleSheet("background: #1D4ED8; border-color: #3B82F6;");
    connect(add_sc_btn, &QPushButton::clicked, this, &StudioCamDock::onAddCustomSceneClicked);

    add_row->addWidget(new QLabel("Scene:"), 0, 0);
    add_row->addWidget(custom_scene_combo_, 0, 1, 1, 2);
    add_row->addWidget(new QLabel("Label:"), 1, 0);
    add_row->addWidget(custom_label_edit_, 1, 1);
    add_row->addWidget(add_sc_btn, 1, 2);
    add_row->addWidget(new QLabel("Action:"), 2, 0);
    add_row->addWidget(custom_mode_combo_, 2, 1, 1, 2);
    add_row->setColumnStretch(1, 1);
    custom_layout->addLayout(add_row);

    custom_chips_layout_ = new QVBoxLayout();
    custom_chips_layout_->setSpacing(4);
    custom_layout->addLayout(custom_chips_layout_);

    allow_mobile_switch_cb_ = new QCheckBox("Allow mobile scene switching (off by default)", custom_card);
    allow_mobile_switch_cb_->setToolTip("Allow connected phones and browser views to switch OBS scenes");
    allow_mobile_switch_cb_->setChecked(CameraHub::instance().allow_mobile_scene_switch());
    connect(allow_mobile_switch_cb_, &QCheckBox::toggled, this, [](bool checked) {
        CameraHub::instance().set_allow_mobile_scene_switch(checked);
    });
    custom_layout->addWidget(allow_mobile_switch_cb_);

    auto* pause_grid = new QGridLayout();
    pause_grid->setSpacing(5);
    pause_action_combo_ = new QComboBox(custom_card);
    pause_action_combo_->addItem("Deactivate & Hide Source in Scene", "deactivate_hide");
    pause_action_combo_->addItem("Deactivate + Switch Fallback Scene", "switch_fallback_scene");
    int pa_idx = pause_action_combo_->findData(QString::fromStdString(CameraHub::instance().pause_action()));
    if (pa_idx >= 0) pause_action_combo_->setCurrentIndex(pa_idx);

    pause_fallback_combo_ = new QComboBox(custom_card);
    connect(pause_action_combo_, &QComboBox::currentIndexChanged, this, &StudioCamDock::onPausePolicyChanged);
    connect(pause_fallback_combo_, &QComboBox::currentIndexChanged, this, &StudioCamDock::onPausePolicyChanged);

    pause_grid->addWidget(new QLabel("On Pause:"), 0, 0);
    pause_grid->addWidget(pause_action_combo_, 0, 1);
    pause_grid->addWidget(new QLabel("Fallback:"), 1, 0);
    pause_grid->addWidget(pause_fallback_combo_, 1, 1);
    pause_grid->setColumnStretch(1, 1);
    custom_layout->addLayout(pause_grid);
    body_layout->addWidget(custom_card);

    body_layout->addStretch();
    scroll->setWidget(body);
    outer->addWidget(scroll, 1);

    // Signals from Hub & Intercom
    connect(&CameraHub::instance(), &CameraHub::rosterUpdated, this, &StudioCamDock::refreshRoster);
    connect(&CameraHub::instance(), &CameraHub::cameraPauseChanged, this, [this](const QString& name, bool paused) {
        if (paused) {
            showAlert(AlertSeverity::Warning, QString("%1 PAUSED (source deactivated in OBS)").arg(name));
        } else {
            showAlert(AlertSeverity::Success, QString("%1 RESUMED (source activated in OBS)").arg(name));
        }
    });
    connect(&CameraHub::instance(), &CameraHub::cueAcknowledged, this, [this](const QString& dev, const QString& cue) {
        QString label = dev;
        CameraRecord rec;
        if (CameraHub::instance().find_camera_by_device(dev.toStdString(), rec)) {
            label = QString::fromStdString(rec.name);
        }
        const QString txt = QString("COPY from %1: %2").arg(label, cue);
        rx_label_->setText(txt);
        showAlert(AlertSeverity::Success, txt);
    });
    connect(&IntercomEngine::instance(), &IntercomEngine::rxActivityChanged, this, [this](bool, uint32_t src_id) {
        const QString txt = QString("INCOMING PTT from Cam #%1").arg(src_id);
        rx_label_->setText(txt);
        showAlert(AlertSeverity::Warning, txt);
    });
    connect(&IntercomEngine::instance(), &IntercomEngine::txLevelChanged, this, [this](float rms) {
        int pct = std::clamp(static_cast<int>(rms * 350.0f), 0, 100);
        tx_meter_->setValue(pct);
    });
    connect(&IntercomEngine::instance(), &IntercomEngine::pttStateChanged, this, [this](bool active) {
        updatePttVisuals(active);
    });

    refreshRoster();
}

void StudioCamDock::onRefreshAudioClicked() {
    QString prev_mic = mic_combo_->currentText();
    QString prev_ear = headset_combo_->currentText();
    if (prev_mic.isEmpty()) prev_mic = QString::fromStdString(CameraHub::instance().pref_mic_desc());
    if (prev_ear.isEmpty()) prev_ear = QString::fromStdString(CameraHub::instance().pref_ear_desc());

    mic_combo_->blockSignals(true);
    headset_combo_->blockSignals(true);
    mic_combo_->clear();
    headset_combo_->clear();

    for (const auto& d : QMediaDevices::audioInputs()) {
        mic_combo_->addItem(d.description(), QVariant::fromValue(d));
    }
    for (const auto& d : QMediaDevices::audioOutputs()) {
        headset_combo_->addItem(d.description(), QVariant::fromValue(d));
    }

    int mi = mic_combo_->findText(prev_mic);
    if (mi >= 0) mic_combo_->setCurrentIndex(mi);
    int ei = headset_combo_->findText(prev_ear);
    if (ei >= 0) headset_combo_->setCurrentIndex(ei);

    mic_combo_->blockSignals(false);
    headset_combo_->blockSignals(false);

    if (mic_combo_->currentIndex() >= 0) {
        IntercomEngine::instance().set_input_device(mic_combo_->currentData().value<QAudioDevice>());
    }
    if (headset_combo_->currentIndex() >= 0) {
        IntercomEngine::instance().set_output_device(headset_combo_->currentData().value<QAudioDevice>());
    }
}

void StudioCamDock::onTransitionClicked() {
    if (obs_frontend_preview_program_mode_active()) {
        obs_frontend_preview_program_trigger_transition();
    }
}

void StudioCamDock::updatePttVisuals(bool transmitting) {
    if (transmitting) {
        ptt_btn_->setStyleSheet("background: #DC2626; border-color: #FCA5A5; padding: 10px; font-weight: 800;");
        ptt_btn_->setText("TRANSMITTING ON AIR/IFB...");
    } else {
        ptt_btn_->setStyleSheet("background: #D97706; border-color: #FBBF24; padding: 10px; font-weight: 800;");
        ptt_btn_->setText("HOLD TO TALK (PTT)");
    }
}

void StudioCamDock::showAlert(AlertSeverity sev, const QString& text) {
    QString bg, border, fg = "#FFFFFF";
    switch (sev) {
        case AlertSeverity::Critical: bg = "#7F1D1D"; border = "#EF4444"; break;
        case AlertSeverity::Warning:  bg = "#78350F"; border = "#F59E0B"; break;
        case AlertSeverity::Success:  bg = "#064E3B"; border = "#10B981"; break;
        case AlertSeverity::Info:     bg = "#1E3A8A"; border = "#3B82F6"; break;
    }
    alert_frame_->setStyleSheet(QString("QFrame { background: %1; border: 1px solid %2; border-radius: 6px; }").arg(bg, border));
    alert_label_->setStyleSheet(QString("color: %1; background: transparent; font-weight: 700;").arg(fg));
    alert_label_->setText(text);
    alert_frame_->setVisible(true);
}

void StudioCamDock::selectCamera(const std::string& device_id) {
    selected_device_id_ = device_id;
    rebuildCameraCards();
}

void StudioCamDock::rebuildCameraCards() {
    while (QLayoutItem* item = cards_layout_->takeAt(0)) {
        if (QWidget* w = item->widget()) w->deleteLater();
        delete item;
    }

    const auto cams = CameraHub::instance().cameras();
    cam_count_badge_->setText(QString("%1 %2").arg(cams.size()).arg(cams.size() == 1 ? "CAM" : "CAMS"));
    cam_count_badge_->setStyleSheet(QString(
        "background: %1; color: %2; border-radius: 9px; padding: 2px 7px; font-size: 10px; font-weight: 800;"
    ).arg(cams.empty() ? "#1E293B" : "#065F46", cams.empty() ? "#94A3B8" : "#6EE7B7"));

    if (cams.empty()) {
        const QString lan = detectPrimaryLanIp();
        auto* empty = new QLabel(
            QString("No cameras connected yet.\n• Mobile App: auto-discovery active on UDP :47473 (Hub LAN %1:47471)\n• Browser (Chrome/Safari): open http://localhost:%2 here, or %3 on another device")
                .arg(lan)
                .arg(BrowserCamServer::instance().http_port())
                .arg(BrowserCamServer::instance().lan_url("")),
            this);
        empty->setWordWrap(true);
        empty->setStyleSheet("color: #64748B; padding: 10px; background: #0A0D14; border: 1px dashed #242E42; border-radius: 6px;");
        cards_layout_->addWidget(empty);
        return;
    }

    if (selected_device_id_.empty()) {
        selected_device_id_ = cams.front().device_id;
    }

    for (const auto& c : cams) {
        SourceTally st = TallyEngine::instance().tally_for_source(c.source_name.empty() ? c.name : c.source_name);
        const bool is_selected = (c.device_id == selected_device_id_);

        QString tally_color = "#475569";
        QString tally_text = "STANDBY";
        QString tally_fg = "#CBD5E1";
        if (st.state == TallyState::Program) {
            tally_color = "#EF4444";
            tally_text = "LIVE";
            tally_fg = "#FFFFFF";
        } else if (st.state == TallyState::Preview) {
            tally_color = "#00E676";
            tally_text = "PREVIEW";
            tally_fg = "#000000";
        }

        auto* card = new QFrame(this);
        card->setStyleSheet(QString(
            "QFrame { background: %1; border: 1px solid %2; border-left: 5px solid %3; border-radius: 6px; }"
        ).arg(is_selected ? "#1A2438" : "#0E131E",
              is_selected ? "#38BDF8" : "#222C40",
              c.video_paused ? "#F59E0B" : tally_color));

        auto* cv = new QVBoxLayout(card);
        cv->setContentsMargins(8, 6, 8, 6);
        cv->setSpacing(4);

        auto* row1 = new QHBoxLayout();
        row1->setSpacing(6);
        auto* name_btn = new QPushButton(QString("#%1 %2 (%3)")
            .arg(c.cam_id)
            .arg(QString::fromStdString(c.name))
            .arg(QString::fromStdString(c.os).toUpper()), card);
        name_btn->setMinimumWidth(0);
        name_btn->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        name_btn->setStyleSheet("background: transparent; border: none; text-align: left; padding: 0; font-weight: 800; font-size: 12px;");
        const std::string dev_id = c.device_id;
        connect(name_btn, &QPushButton::clicked, this, [this, dev_id]() { selectCamera(dev_id); });

        const uint32_t cid = c.cam_id;
        auto* add_btn = new QPushButton("+ Scene", card);
        add_btn->setFixedHeight(20);
        add_btn->setToolTip("Add this camera directly to the current OBS scene and link tally");
        add_btn->setStyleSheet("background: #065F46; color: #ECFDF5; border: 1px solid #10B981; border-radius: 9px; padding: 1px 7px; font-size: 10px; font-weight: 700;");
        const std::string cam_name = c.name;
        const std::string cam_ip = c.peer_ip;
        const std::string cam_src_name = c.source_name;
        connect(add_btn, &QPushButton::clicked, this, [this, dev_id, cid, cam_name, cam_ip, cam_src_name]() {
            obs_source_t* scene_src = CameraHub::editing_scene();
            if (!scene_src) {
                showAlert(AlertSeverity::Warning, "No active OBS scene selected.");
                return;
            }
            obs_scene_t* scene = obs_scene_from_source(scene_src);
            if (!scene) {
                obs_source_release(scene_src);
                showAlert(AlertSeverity::Warning, "Current view is not a valid OBS scene.");
                return;
            }

            std::string desired = !cam_src_name.empty() ? cam_src_name : ("StudioCam #" + std::to_string(cid) + " " + cam_name);
            obs_source_t* existing = obs_get_source_by_name(desired.c_str());
            if (existing && std::string(obs_source_get_id(existing)) != "studiocam_obs") {
                obs_source_release(existing);
                existing = nullptr;
                desired = "StudioCam #" + std::to_string(cid) + " " + cam_name + " (" + dev_id.substr(0, 4) + ")";
            }

            obs_data_t* settings = obs_data_create();
            obs_data_set_string(settings, "device_id", dev_id.c_str());
            if (!cam_ip.empty()) {
                obs_data_set_string(settings, "wifi_ip", cam_ip.c_str());
            }
            obs_data_set_int(settings, "media_port", 47470);
            obs_data_set_bool(settings, "use_hw", true);
            obs_data_set_bool(settings, "activated", true);

            obs_source_t* cam_src = existing;
            if (!cam_src) {
                cam_src = obs_source_create("studiocam_obs", desired.c_str(), settings, nullptr);
            } else {
                obs_source_update(cam_src, settings);
            }
            obs_data_release(settings);

            if (cam_src) {
                const char* actual_name = obs_source_get_name(cam_src);
                if (!obs_scene_find_source(scene, actual_name)) {
                    obs_scene_add(scene, cam_src);
                }
                obs_source_set_enabled(cam_src, true);
                if (actual_name && actual_name[0]) {
                    CameraHub::instance().bind_device_to_source(dev_id, actual_name);
                }
                showAlert(AlertSeverity::Success,
                    QString("Added '%1' to scene '%2' (%3).")
                        .arg(QString::fromUtf8(actual_name ? actual_name : desired.c_str()),
                             QString::fromUtf8(obs_source_get_name(scene_src)),
                             QString::fromStdString(cam_ip.empty() ? "USB" : cam_ip)));
                obs_source_release(cam_src);
            } else {
                showAlert(AlertSeverity::Critical, "Failed to create StudioCam source.");
            }
            obs_source_release(scene_src);
            refreshRoster();
        });

        auto* talk_pick_btn = new QPushButton("Talk", card);
        talk_pick_btn->setFixedHeight(20);
        talk_pick_btn->setStyleSheet("background: #1E293B; border: 1px solid #334155; border-radius: 9px; padding: 1px 7px; font-size: 10px;");
        connect(talk_pick_btn, &QPushButton::clicked, this, [this, dev_id, cid]() {
            selectCamera(dev_id);
            int idx = target_combo_->findData(static_cast<uint>(cid));
            if (idx >= 0) target_combo_->setCurrentIndex(idx);
        });

        auto* tally_badge = new QLabel(c.video_paused ? "PAUSED" : tally_text, card);
        tally_badge->setStyleSheet(QString("background: %1; color: %2; padding: 2px 7px; border-radius: 9px; font-size: 10px; font-weight: 800;")
            .arg(c.video_paused ? "#F59E0B" : tally_color, c.video_paused ? "#000000" : tally_fg));

        row1->addWidget(name_btn, 1);
        row1->addWidget(tally_badge);
        cv->addLayout(row1);

        auto* row2 = new QHBoxLayout();
        QString hs = c.headset_connected ? "IFB Ready" : "Cues Only";
        QString hs_col = c.headset_connected ? "#10B981" : "#F59E0B";
        QString bat_col = (c.battery_pct >= 0 && c.battery_pct <= 20) ? "#EF4444" : "#94A3B8";
        QString src_tag = c.source_name.empty() ? "Unlinked" : QString("Source: %1").arg(QString::fromStdString(c.source_name));
        auto* meta = new QLabel(QString("<span style='color:%1;font-weight:700;'>%2</span> • %3 • <span style='color:%4;'>Bat %5%</span> • %6 • %7")
            .arg(hs_col, hs, src_tag, bat_col)
            .arg(c.battery_pct)
            .arg(QString::fromStdString(c.thermal))
            .arg(QString::fromStdString(c.peer_ip.empty() ? "USB" : c.peer_ip)), card);
        meta->setWordWrap(true);
        meta->setStyleSheet("font-size: 10px; border: none; background: transparent;");
        row2->addWidget(meta, 1);
        cv->addLayout(row2);

        auto* row3 = new QHBoxLayout();
        row3->setSpacing(5);
        row3->addWidget(add_btn);
        row3->addWidget(talk_pick_btn);
        row3->addStretch();
        if (!c.last_ack.empty()) {
            auto* ack_lbl = new QLabel(QString::fromStdString(c.last_ack), card);
            ack_lbl->setStyleSheet("background: #064E3B; color: #34D399; padding: 1px 6px; border-radius: 6px; font-size: 10px; font-weight: 700; border: none;");
            row3->addWidget(ack_lbl);
        }
        cv->addLayout(row3);
        cards_layout_->addWidget(card);
    }
}

void StudioCamDock::refreshRoster() {
    const QString lan = detectPrimaryLanIp();
    host_badge_->setText(QString("LAN %1:47471").arg(lan));
    if (browser_url_lbl_) {
        const QString web_url = BrowserCamServer::instance().lan_url("");
        browser_url_lbl_->setText(QString("%1  |  localhost:%2").arg(web_url).arg(BrowserCamServer::instance().http_port()));
    }
    const auto cams = CameraHub::instance().cameras();
    const auto snap = TallyEngine::instance().snapshot();

    transition_btn_->setVisible(snap.studio_mode);

    if (snap.streaming || snap.recording) {
        QString air = snap.streaming ? "ON AIR" : "REC";
        tally_banner_->setText(QString("%1 • PGM: %2  |  PVW: %3")
            .arg(air,
                 QString::fromStdString(snap.program_scene),
                 snap.studio_mode ? QString::fromStdString(snap.preview_scene) : "Off"));
        tally_banner_->setStyleSheet(
            "background: #991B1B; color: #FFFFFF; font-weight: 800; font-size: 11px; "
            "padding: 7px; border-radius: 7px; border: 1px solid #EF4444;"
        );
    } else {
        tally_banner_->setText(QString("STANDBY • PGM: %1  |  PVW: %2")
            .arg(QString::fromStdString(snap.program_scene),
                 snap.studio_mode ? QString::fromStdString(snap.preview_scene) : "Off"));
        tally_banner_->setStyleSheet(
            "background: #161E2E; color: #F8FAFC; font-weight: 800; font-size: 11px; "
            "padding: 7px; border-radius: 7px; border: 1px solid #2A354B;"
        );
    }

    const uint32_t prev_target = target_combo_->currentData().toUInt();
    target_combo_->clear();
    target_combo_->addItem("ALL CAMERAS", 0);

    std::set<std::string> current_devs;
    for (const auto& c : cams) {
        current_devs.insert(c.device_id);
        target_combo_->addItem(
            QString("Cam %1 (%2)").arg(c.cam_id).arg(QString::fromStdString(c.name)),
            static_cast<uint>(c.cam_id));

        if (c.battery_pct >= 0 && c.battery_pct <= 15) {
            showAlert(AlertSeverity::Critical, QString("LOW BATTERY: %1 at %2%!").arg(QString::fromStdString(c.name)).arg(c.battery_pct));
        } else if (c.thermal != "nominal" && !c.thermal.empty()) {
            showAlert(AlertSeverity::Critical, QString("THERMAL ALERT: %1 (%2)").arg(QString::fromStdString(c.name), QString::fromStdString(c.thermal)));
        } else if (!known_devices_.count(c.device_id)) {
            if (!c.headset_connected) {
                showAlert(AlertSeverity::Warning, QString("%1 connected WITHOUT headset (cues-only)").arg(QString::fromStdString(c.name)));
            } else {
                showAlert(AlertSeverity::Info, QString("%1 connected (Headset ready)").arg(QString::fromStdString(c.name)));
            }
        }
    }

    for (const auto& old_dev : known_devices_) {
        if (!current_devs.count(old_dev)) {
            showAlert(AlertSeverity::Critical, QString("CAMERA DISCONNECTED: %1").arg(QString::fromStdString(old_dev)));
        }
    }
    known_devices_ = std::move(current_devs);

    int restore_idx = target_combo_->findData(static_cast<uint>(prev_target));
    if (restore_idx >= 0) target_combo_->setCurrentIndex(restore_idx);

    const QString prev_sc = custom_scene_combo_->currentText();
    const QString prev_fb = pause_fallback_combo_->currentText();
    const QString saved_fb = QString::fromStdString(CameraHub::instance().pause_fallback_scene());
    custom_scene_combo_->blockSignals(true);
    pause_fallback_combo_->blockSignals(true);
    custom_scene_combo_->clear();
    pause_fallback_combo_->clear();
    for (const auto& s : snap.scene_names) {
        QString qs = QString::fromStdString(s);
        custom_scene_combo_->addItem(qs);
        pause_fallback_combo_->addItem(qs);
    }
    int sc_i = custom_scene_combo_->findText(prev_sc);
    if (sc_i >= 0) custom_scene_combo_->setCurrentIndex(sc_i);
    int fb_i = pause_fallback_combo_->findText(!saved_fb.isEmpty() ? saved_fb : prev_fb);
    if (fb_i >= 0) pause_fallback_combo_->setCurrentIndex(fb_i);
    custom_scene_combo_->blockSignals(false);
    pause_fallback_combo_->blockSignals(false);

    rebuildCustomSceneChips();
    rebuildCameraCards();
}

void StudioCamDock::rebuildCustomSceneChips() {
    while (QLayoutItem* item = custom_chips_layout_->takeAt(0)) {
        if (QWidget* w = item->widget()) w->deleteLater();
        delete item;
    }

    const auto snap = TallyEngine::instance().snapshot();
    const auto scene_slots = CameraHub::instance().custom_scenes();

    for (const auto& scene_name_std : snap.scene_names) {
        const QString sc = QString::fromStdString(scene_name_std);
        bool enabled = false;
        QString label = sc;
        std::string mode = "program_or_cut";
        for (const auto& s : scene_slots) {
            if (s.scene == scene_name_std) {
                enabled = true;
                label = QString::fromStdString(s.label);
                mode = s.mode;
                break;
            }
        }

        const bool is_live = (scene_name_std == snap.program_scene);
        const bool is_pvw = (snap.studio_mode && scene_name_std == snap.preview_scene && !is_live);

        auto* row = new QFrame(this);
        row->setStyleSheet(QString(
            "QFrame { background: #0C1019; border: 1px solid %1; border-radius: 6px; }"
        ).arg(is_live ? "#EF4444" : (is_pvw ? "#00E676" : "#222C40")));
        auto* h = new QHBoxLayout(row);
        h->setContentsMargins(6, 4, 6, 4);
        h->setSpacing(6);

        auto* cb = new QCheckBox(row);
        cb->setChecked(enabled);
        cb->setToolTip("Show this scene in StudioCam phone Scene Changer");

        auto* label_edit = new QLineEdit(label, row);
        label_edit->setStyleSheet("background: #070A0F; border: 1px solid #222C40; border-radius: 4px; padding: 3px 6px; color: #F8FAFC;");

        auto sync_selection = [sc, cb, label_edit, mode]() {
            auto cur = CameraHub::instance().custom_scenes();
            cur.erase(std::remove_if(cur.begin(), cur.end(), [&](const CustomSceneSlot& x) {
                return x.scene == sc.toStdString();
            }), cur.end());
            if (cb->isChecked()) {
                CustomSceneSlot slot;
                slot.scene = sc.toStdString();
                QString lbl = label_edit->text().trimmed();
                slot.label = (lbl.isEmpty() ? sc : lbl).toStdString();
                slot.mode = mode;
                cur.push_back(slot);
            }
            CameraHub::instance().set_custom_scenes(cur);
        };

        connect(cb, &QCheckBox::toggled, this, [sync_selection](bool) { sync_selection(); });
        connect(label_edit, &QLineEdit::editingFinished, this, [cb, sync_selection]() {
            if (cb->isChecked()) sync_selection();
        });

        auto* go_btn = new QPushButton(is_live ? "LIVE" : (is_pvw ? "PVW" : "1x PVW"), row);
        go_btn->setFixedWidth(56);
        go_btn->setToolTip("Single-click: OBS Preview (PVW) • Double-click: Go Live (PGM)");
        go_btn->setStyleSheet(QString("background: %1; color: %2; border: none; border-radius: 4px; padding: 4px; font-weight: 800; font-size: 10px;")
            .arg(is_live ? "#DC2626" : (is_pvw ? "#10B981" : "#1D4ED8"),
                 is_pvw ? "#000000" : "#FFFFFF"));

        auto* click_timer = new QTimer(go_btn);
        click_timer->setSingleShot(true);
        click_timer->setInterval(250);
        auto switch_scene = [sc](bool go_live) {
            obs_source_t* found = nullptr;
            struct obs_frontend_source_list list = {};
            obs_frontend_get_scenes(&list);
            for (size_t i = 0; i < list.sources.num; ++i) {
                obs_source_t* s = list.sources.array[i];
                if (QString::fromUtf8(obs_source_get_name(s)) == sc) {
                    obs_source_get_ref(s);
                    found = s;
                    break;
                }
            }
            obs_frontend_source_list_free(&list);
            if (found) {
                if (go_live) {
                    if (obs_frontend_preview_program_mode_active()) {
                        obs_frontend_set_current_preview_scene(found);
                        obs_frontend_preview_program_trigger_transition();
                    } else {
                        obs_frontend_set_current_scene(found);
                    }
                } else {
                    if (!obs_frontend_preview_program_mode_active()) {
                        obs_frontend_set_preview_program_mode(true);
                    }
                    obs_frontend_set_current_preview_scene(found);
                }
                obs_source_release(found);
            }
        };
        connect(click_timer, &QTimer::timeout, go_btn, [switch_scene]() { switch_scene(false); });
        connect(go_btn, &QPushButton::clicked, go_btn, [click_timer, switch_scene]() {
            if (click_timer->isActive()) {
                click_timer->stop();
                switch_scene(true);
            } else {
                click_timer->start();
            }
        });

        auto* sc_lbl = new QLabel(sc, row);
        sc_lbl->setMinimumWidth(0);
        sc_lbl->setMaximumWidth(110);
        sc_lbl->setToolTip(sc);
        sc_lbl->setStyleSheet("background: transparent; color: #CBD5E1; font-size: 11px;");

        h->addWidget(cb);
        h->addWidget(sc_lbl);
        h->addWidget(label_edit, 1);
        h->addWidget(go_btn);
        custom_chips_layout_->addWidget(row);
    }
}

void StudioCamDock::onAddCustomSceneClicked() {
    const QString scene = custom_scene_combo_->currentText().trimmed();
    if (scene.isEmpty()) return;
    QString label = custom_label_edit_->text().trimmed();
    if (label.isEmpty()) label = scene;
    const QString mode = custom_mode_combo_->currentData().toString();

    auto cur = CameraHub::instance().custom_scenes();
    cur.erase(std::remove_if(cur.begin(), cur.end(), [&](const CustomSceneSlot& x) {
        return x.scene == scene.toStdString();
    }), cur.end());
    CustomSceneSlot slot;
    slot.label = label.toStdString();
    slot.scene = scene.toStdString();
    slot.mode = mode.toStdString();
    cur.push_back(slot);
    CameraHub::instance().set_custom_scenes(cur);
    custom_label_edit_->clear();
    rebuildCustomSceneChips();
    showAlert(AlertSeverity::Success, QString("Added '%1' → %2 to phone Scene Changer").arg(label, scene));
}

void StudioCamDock::onPausePolicyChanged() {
    const QString action = pause_action_combo_->currentData().toString();
    const QString fb = pause_fallback_combo_->currentText();
    CameraHub::instance().set_pause_policy(action.toStdString(), fb.toStdString());
}

void StudioCamDock::onAddToSceneClicked() {
    CameraRecord rec;
    if (selected_device_id_.empty() || !CameraHub::instance().find_camera_by_device(selected_device_id_, rec)) {
        showAlert(AlertSeverity::Warning, "Select a connected camera first.");
        return;
    }
    obs_source_t* scene_src = CameraHub::editing_scene();
    if (!scene_src) return;
    obs_scene_t* scene = obs_scene_from_source(scene_src);
    if (scene) {
        obs_data_t* settings = obs_data_create();
        obs_data_set_string(settings, "device_id", rec.device_id.c_str());
        obs_data_set_string(settings, "wifi_ip", rec.peer_ip.c_str());
        obs_data_set_bool(settings, "enable_audio", false);
        const std::string desired = !rec.source_name.empty()
            ? rec.source_name
            : ("StudioCam #" + std::to_string(rec.cam_id) + " " + rec.name);
        obs_source_t* cam_src = obs_source_create("studiocam_obs", desired.c_str(), settings, nullptr);
        if (cam_src) {
            const char* actual_name = obs_source_get_name(cam_src);
            obs_scene_add(scene, cam_src);
            obs_source_t* fx = obs_source_create("studiocam_fx", "StudioCam Pro FX", nullptr, nullptr);
            if (fx) {
                obs_source_filter_add(cam_src, fx);
                obs_source_release(fx);
            }
            if (actual_name && actual_name[0]) {
                CameraHub::instance().bind_device_to_source(rec.device_id, actual_name);
            }
            showAlert(AlertSeverity::Success, QString("Added '%1' + StudioCam FX to current scene")
                .arg(QString::fromUtf8(actual_name ? actual_name : desired.c_str())));
            obs_source_release(cam_src);
        }
        obs_data_release(settings);
    }
    obs_source_release(scene_src);
}

void StudioCamDock::onApplyControlsClicked() {
    if (selected_device_id_.empty()) return;
    QJsonObject params;
    params["lens"] = lens_combo_->currentText();
    params["iso"] = iso_slider_->value();
    params["wbKelvin"] = wb_slider_->value();
    params["focusMode"] = "manual";
    params["focusDist"] = focus_slider_->value() / 100.0;

    QJsonObject ptz;
    ptz["zoom"] = zoom_slider_->value() / 10.0;
    ptz["panX"] = 0.0;
    ptz["panY"] = 0.0;
    ptz["autoFrame"] = auto_frame_cb_->isChecked();
    params["ptz"] = ptz;

    CameraHub::instance().send_cam_settings(selected_device_id_, params);
    showAlert(AlertSeverity::Info, "Applied remote camera parameters");
}

void StudioCamDock::onResetAutoClicked() {
    if (selected_device_id_.empty()) return;
    QJsonObject params;
    params["lens"] = "wide";
    params["zoom"] = 1.0;
    CameraHub::instance().send_cam_settings(selected_device_id_, params);
    showAlert(AlertSeverity::Info, "Reset camera to wide / 1.0x");
}

void StudioCamDock::onPttPressed() {
    uint32_t target = target_combo_->currentData().toUInt();
    IntercomEngine::instance().set_target_cam_id(target);
    IntercomEngine::instance().set_ptt_active(true);

    CameraRecord rec;
    if (target != 0 && CameraHub::instance().find_camera_by_id(target, rec)) {
        CameraHub::instance().send_director_cue(rec.device_id, "OBS Control", "SPEAKING", true);
    } else {
        CameraHub::instance().send_director_cue("ALL", "OBS Control", "SPEAKING", true);
    }
}

void StudioCamDock::onPttReleased() {
    if (latch_active_) return;
    IntercomEngine::instance().set_ptt_active(false);
}

void StudioCamDock::onLatchToggled(bool checked) {
    latch_active_ = checked;
    if (checked) {
        onPttPressed();
        latch_btn_->setStyleSheet("background: #DC2626; border-color: #FCA5A5;");
    } else {
        latch_btn_->setStyleSheet("");
        onPttReleased();
    }
}

void StudioCamDock::onCueClicked(const QString& cue) {
    std::string target = selected_device_id_.empty() ? "ALL" : selected_device_id_;
    CameraHub::instance().send_director_cue(target, "OBS Control", cue.toStdString(), false);
    showAlert(AlertSeverity::Info, QString("Sent visual cue: %1").arg(cue));
}

void StudioCamDock::onCustomCueSend() {
    const QString cue = custom_cue_edit_->text().trimmed();
    if (cue.isEmpty()) return;
    custom_cue_edit_->clear();
    onCueClicked(cue);
}

void StudioCamDock::onAlertCamClicked() {
    std::string target = selected_device_id_.empty() ? "ALL" : selected_device_id_;
    CameraHub::instance().send_director_cue(target, "OBS ALERT", "LOOK AT MONITOR / CHECK TALLY", true);
    showAlert(AlertSeverity::Warning, "Sent urgent alert + vibration to camera");
}

} // namespace studiocam
