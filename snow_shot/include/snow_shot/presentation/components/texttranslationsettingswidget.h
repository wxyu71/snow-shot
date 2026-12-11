#ifndef SNOW_SHOT_TEXTTRANSLATIONSETTINGSWIDGET_H
#define SNOW_SHOT_TEXTTRANSLATIONSETTINGSWIDGET_H

#include "snow_shot/presentation/components/settingscustomwidget.h"
#include "snow_shot/texttranslationconfiguration.h"
#include "snow_shot/translation/translationproviderpriority.h"
#include <QPointer>
#include <array>
#include <optional>

class QVBoxLayout;
class QLabel;
class QFrame;
class QDragEnterEvent;
class QDragMoveEvent;
class QDragLeaveEvent;
class QDropEvent;
namespace snow_shot::presentation::components::form_fields {
class FormField;
}
namespace adqt::widgets {
class AdAlert;
class AdButton;
class AdModal;
class AdFormItem;
class AdLineEdit;
class AdInputNumber;
class AdComboBox;
} // namespace adqt::widgets

class TextTranslationSettingsWidget final : public SettingsCustomWidget {
    Q_OBJECT
  public:
    explicit TextTranslationSettingsWidget(
        snow_shot::presentation::settings::SettingsRuntimeSession& session,
        QWidget* parent = nullptr);
    void applyTheme(const snow_shot::presentation::styles::ThemeColorScheme& scheme) override;
    void retranslateUi() override;

  protected:
    void changeEvent(QEvent* event) override;
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dragMoveEvent(QDragMoveEvent* event) override;
    void dragLeaveEvent(QDragLeaveEvent* event) override;
    void dropEvent(QDropEvent* event) override;

  private:
    void rebuild(bool force = false);
    QStringList visibleProviderIds() const;
    std::optional<int> dropIndex(const QString& id, int y, int* indicatorY = nullptr) const;
    void savePriority(const snow_shot::translation::TranslationProviderPriority& priority);
    void openEditor(const QString& id = {});
    void copyModel(const QString& id);
    void deleteModel(const QString& id);
    bool save(const snow_shot::TextTranslationConfigurations& models);
    void submitEditor(bool saveChanges = true);
    void translateModal();
    snow_shot::presentation::settings::SettingsRuntimeSession& m_session;
    snow_shot::presentation::styles::ThemeColorScheme m_scheme;
    QVBoxLayout* m_rows = nullptr;
    std::optional<snow_shot::TextTranslationConfigurations> m_renderedConfigurations;
    std::optional<snow_shot::translation::TranslationProviderPriority> m_renderedPriority;
    QFrame* m_dropIndicator = nullptr;
    QLabel* m_title = nullptr;
    adqt::widgets::AdButton* m_add = nullptr;
    adqt::widgets::AdAlert* m_error = nullptr;
    QPointer<adqt::widgets::AdModal> m_modal;
    QPointer<adqt::widgets::AdModal> m_deleteModal;
    adqt::widgets::AdAlert* m_modalError = nullptr;
    std::array<adqt::widgets::AdLineEdit*, 4> m_inputs{};
    std::array<adqt::widgets::AdFormItem*, 6> m_fields{};
    std::array<snow_shot::presentation::components::form_fields::FormField*, 6> m_formFields{};
    adqt::widgets::AdComboBox* m_provider = nullptr;
    adqt::widgets::AdInputNumber* m_concurrency = nullptr;
    QString m_editId;
    QString m_deleteId;
    bool m_editing = false;
};
#endif
