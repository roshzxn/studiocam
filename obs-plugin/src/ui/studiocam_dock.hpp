#pragma once

#include <QCheckBox>
#include <QComboBox>
#include <QFrame>
#include <QLabel>
#include <QLineEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QSlider>
#include <QVBoxLayout>
#include <QWidget>
#include <set>
#include <string>

namespace studiocam {

class StudioCamDock : public QWidget {
    Q_OBJECT
public:
    explicit StudioCamDock(QWidget* parent = nullptr);

public slots:
    void refreshRoster();

private slots:
    void onAddToSceneClicked();
    void onApplyControlsClicked();
    void onResetAutoClicked();
    void onPttPressed();
    void onPttReleased();
    void onLatchToggled(bool checked);
    void onCueClicked(const QString& cue);
    void onCustomCueSend();
    void onAlertCamClicked();
    void onAddCustomSceneClicked();
    void onPausePolicyChanged();
    void onRefreshAudioClicked();
    void onTransitionClicked();

private:
    enum class AlertSeverity { Info, Success, Warning, Critical };
    void showAlert(AlertSeverity sev, const QString& text);
    void rebuildCameraCards();
    void rebuildCustomSceneChips();
    void selectCamera(const std::string& device_id);
    void updatePttVisuals(bool transmitting);
    static QString detectPrimaryLanIp();

    // Branded Studio Header & Tally Strip
    QLabel* host_badge_ = nullptr;
    QLabel* cam_count_badge_ = nullptr;
    QLabel* tally_banner_ = nullptr;
    QPushButton* transition_btn_ = nullptr;

    QFrame* alert_frame_ = nullptr;
    QLabel* alert_label_ = nullptr;
    QPushButton* alert_dismiss_btn_ = nullptr;

    // Camera roster
    QLabel* browser_url_lbl_ = nullptr;
    QVBoxLayout* cards_layout_ = nullptr;
    QPushButton* add_scene_btn_ = nullptr;
    QPushButton* ping_alert_btn_ = nullptr;
    QLineEdit* pin_edit_ = nullptr;

    // Built-in OBS Intercom & Visual Cues
    QComboBox* mic_combo_ = nullptr;
    QComboBox* headset_combo_ = nullptr;
    QComboBox* target_combo_ = nullptr;
    QSlider* gain_slider_ = nullptr;
    QLabel* gain_val_lbl_ = nullptr;
    QSlider* gate_slider_ = nullptr;
    QLabel* gate_val_lbl_ = nullptr;
    QProgressBar* tx_meter_ = nullptr;
    QPushButton* ptt_btn_ = nullptr;
    QPushButton* latch_btn_ = nullptr;
    QLineEdit* custom_cue_edit_ = nullptr;
    QLabel* rx_label_ = nullptr;

    // Pro Camera & PTZ Controls
    QComboBox* lens_combo_ = nullptr;
    QSlider* iso_slider_ = nullptr;
    QLabel* iso_val_lbl_ = nullptr;
    QSlider* wb_slider_ = nullptr;
    QLabel* wb_val_lbl_ = nullptr;
    QSlider* focus_slider_ = nullptr;
    QLabel* focus_val_lbl_ = nullptr;
    QSlider* zoom_slider_ = nullptr;
    QLabel* zoom_val_lbl_ = nullptr;
    QCheckBox* auto_frame_cb_ = nullptr;

    // Selectable Scene Changer & Pause Policy
    QComboBox* custom_scene_combo_ = nullptr;
    QLineEdit* custom_label_edit_ = nullptr;
    QComboBox* custom_mode_combo_ = nullptr;
    QVBoxLayout* custom_chips_layout_ = nullptr;
    QCheckBox* allow_mobile_switch_cb_ = nullptr;
    QComboBox* pause_action_combo_ = nullptr;
    QComboBox* pause_fallback_combo_ = nullptr;

    std::string selected_device_id_;
    std::set<std::string> known_devices_;
    bool latch_active_ = false;
};

} // namespace studiocam
