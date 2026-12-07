#ifndef SNOW_SHOT_PRESENTATION_COMPONENTS_CLOUDOCRSETTINGSWIDGET_H
#define SNOW_SHOT_PRESENTATION_COMPONENTS_CLOUDOCRSETTINGSWIDGET_H

#include "snow_shot/presentation/components/settingscustomwidget.h"
#include "snow_shot/presentation/components/cloudocrsettingscontrols.h"
#include "snow_shot/network/baidupaddleocrclient.h"

#include <QCoreApplication>
#include <QPointer>

class QLabel;
class QLineEdit;
class QPushButton;
class QTimer;

class CloudOcrSettingsWidget final : public SettingsCustomWidget {
    Q_DECLARE_TR_FUNCTIONS(CloudOcrSettingsWidget)
  public:
    explicit CloudOcrSettingsWidget(QWidget* parent = nullptr);
    ~CloudOcrSettingsWidget() override;
    void applyTheme(const snow_shot::presentation::styles::ThemeColorScheme& scheme) override;
    void retranslateUi() override;

  private:
    void save();
    void scheduleAutoSave();
    void flushAutoSave();
    bool persistOptions(const snow_shot::network::BaiduPaddleOcrClient::Options& options,
                        bool reportSuccess);
    void testConnection();
    void setTesting(bool busy);
    void rebuildOutputFormats();
    void updateEngineUi();
    snow_shot::network::BaiduPaddleOcrClient::Options currentOptions() const;

    QLabel* m_engineLabel = nullptr;
    QLabel* m_outputLabel = nullptr;
    QLabel* m_endpointLabel = nullptr;
    QLabel* m_tokenLabel = nullptr;
    QLabel* m_modelLabel = nullptr;
    QLabel* m_status = nullptr;
    snow_shot::presentation::components::CloudOcrSelect m_engine;
    snow_shot::presentation::components::CloudOcrSelect m_output;
    QLineEdit* m_endpoint = nullptr;
    QLineEdit* m_token = nullptr;
    snow_shot::presentation::components::CloudOcrSelect m_model;
    QPushButton* m_save = nullptr;
    QPushButton* m_test = nullptr;
    QPushButton* m_getToken = nullptr;
    snow_shot::network::BaiduPaddleOcrClient* m_probe = nullptr;
    QTimer* m_autoSaveTimer = nullptr;
    bool m_testing = false;
};
#endif
