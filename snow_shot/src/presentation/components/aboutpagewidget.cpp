#include "snow_shot/app/edition.h"
#include "snow_shot/presentation/components/aboutpagewidget.h"

#include "brandwordmark_p.h"
#include "snow_shot/presentation/components/pagecontainerwidget.h"
#include "snow_shot/presentation/styles/mainwindowcomponenttoken.h"
#include "snow_shot/presentation/styles/thememanager.h"
#include "snow_shot/update/updateservice.h"
#include "snow_shot/app/distribution.h"

#include "antd_icons.h"
#include "icon_renderer.h"
#include "widgets/button.h"
#include "widgets/divider.h"
#include "widgets/progress.h"
#include "widgets/spin.h"
#include "theme/theme.h"
#include "widgets/scroll_area.h"

#include <QAbstractButton>
#include <QApplication>
#include <QClipboard>
#include <QDesktopServices>
#include <QEvent>
#include <QFontMetrics>
#include <QFrame>
#include <QGraphicsDropShadowEffect>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QRegularExpression>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace {
namespace styles = snow_shot::presentation::styles;
namespace custom = snow_shot::presentation::icons::custom;
namespace outlined = adqt::icons::antd::outlined;
using adqt::widgets::AdButton;
using adqt::widgets::AdDivider;

// Link palettes are derived from an opaque seed, while the text tokens use alpha.
QColor linkColor(const QColor& text, const QColor& surface) {
    const float alpha = text.alphaF();
    return QColor::fromRgbF(std::lerp(surface.redF(), text.redF(), alpha),
                            std::lerp(surface.greenF(), text.greenF(), alpha),
                            std::lerp(surface.blueF(), text.blueF(), alpha));
}

QLabel* aboutLabel(const QString& objectName, QWidget* parent) {
    auto* label = new QLabel(parent);
    label->setObjectName(objectName);
    label->setTextFormat(Qt::PlainText);
    label->setWordWrap(true);
    label->setMinimumWidth(0);
    label->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    return label;
}

void styleAboutLabel(QLabel* label, int pixelSize, QFont::Weight weight, const QColor& color) {
    QFont font = label->font();
    font.setPixelSize(pixelSize);
    font.setWeight(weight);
    label->setFont(font);
    label->setForegroundRole(QPalette::WindowText);
    QPalette palette = label->palette();
    palette.setColor(QPalette::WindowText, color);
    label->setPalette(palette);
}

int fitVersionLabel(QLabel* label, int availableWidth, int pixelSize) {
    const auto margins = label->contentsMargins();
    const int width = qMax(1, availableWidth);
    const int padding = margins.left() + margins.right();
    const int textWidth = qMax(1, width - padding);
    const auto text = label->text();
    auto font = label->font();
    font.setPixelSize(pixelSize);
    const int naturalWidth = QFontMetrics(font).size(Qt::TextSingleLine, text).width();
    const bool wrap = naturalWidth > textWidth;
    // QLabel wraps at word boundaries. Only shrink if a single word still overflows.
    const QRect bounds(0, 0, textWidth, QWIDGETSIZE_MAX);
    while (wrap && font.pixelSize() > 1) {
        const int required =
            QFontMetrics(font).boundingRect(bounds, Qt::TextWordWrap, text).width();
        if (required <= textWidth) {
            break;
        }
        font.setPixelSize(qMax(1, font.pixelSize() * textWidth / required));
    }
    if (font != label->font()) {
        label->setFont(font);
    }
    label->setWordWrap(wrap);
    // The centered layouts can otherwise cap a wrapped label at its single-line size hint.
    label->setMinimumSize(wrap ? QSize(width, label->heightForWidth(width)) : QSize(0, 0));
    return naturalWidth + padding;
}

QPixmap aboutIcon(const adqt::icons::IconRef& icon, const QSize& size, const QWidget* widget,
                  const QColor& color = {}) {
    adqt::icons::IconRenderRequest request;
    request.logicalSize = size;
    request.devicePixelRatio = widget->devicePixelRatioF();
    const auto colored =
        color.isValid() ? icon.withColors(adqt::icons::IconColors::primary(color)) : icon;
    return adqt::icons::renderIconPixmap(colored, request);
}

AdButton* aboutButton(QWidget* parent, const QString& name, AdButton::ButtonStyle style) {
    auto* button = new AdButton(parent);
    button->setObjectName(name);
    button->setButtonStyle(style);
    button->setFocusPolicy(Qt::StrongFocus);
    button->setSizeClass(AdButton::SizeClass::Small);
    button->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    return button;
}

class AboutHeroSurface final : public QFrame {
  public:
    explicit AboutHeroSurface(QWidget* parent) : QFrame(parent) {}

    void setTheme(const styles::ThemeColorScheme& scheme) {
        const bool dark = scheme.appearance == styles::ThemeAppearance::Dark;
        const QColor sky(dark ? "#497da9" : "#c5e3fa");
        m_start = blendAboutColor(sky, scheme.map.colorBgContainer, dark ? 0.22 : 0.30);
        m_end = blendAboutColor(sky, scheme.map.colorBgContainer, dark ? 0.05 : 0.04);
        m_radius = styles::buildMainWindowComponentMetricToken(scheme).cardRadius;
        update();
    }

  protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        QPainterPath path;
        path.addRoundedRect(QRectF(rect()), m_radius, m_radius);
        path.addRect(QRectF(0, m_radius, width(), height() - m_radius));
        path.setFillRule(Qt::WindingFill);
        QLinearGradient gradient(rect().topLeft(), QPointF(rect().left(), rect().bottom()));
        gradient.setColorAt(0, styles::mainWindowBackgroundColor(this, m_start));
        gradient.setColorAt(1, styles::mainWindowBackgroundColor(this, m_end));
        painter.fillPath(path, gradient);
    }

  private:
    QColor m_start;
    QColor m_end;
    int m_radius = 10;
};

class AboutArtwork final : public QWidget {
  public:
    explicit AboutArtwork(QWidget* parent) : QWidget(parent) {
        setObjectName(QStringLiteral("aboutArtwork"));
        setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
        setAttribute(Qt::WA_TransparentForMouseEvents);
        QFile file(QStringLiteral(":/snow_shot/about/illustration.svg"));
        if (file.open(QIODevice::ReadOnly)) {
            m_source = file.readAll();
        }
    }

    void refresh(const styles::ThemeColorScheme& scheme) {
        QByteArray svg = m_source;
        const auto translated = [](const char* source) {
            return QCoreApplication::translate("AboutPageWidget", source).toHtmlEscaped().toUtf8();
        };
        svg.replace("{{product}}",
                    snow_shot::app::edition::isMini
                        ? snow_shot::app::edition::productName().toHtmlEscaped().toUtf8()
                        : translated(QT_TRANSLATE_NOOP("AboutPageWidget", "Snow Shot")));
        svg.replace("{{moment}}",
                    translated(QT_TRANSLATE_NOOP("AboutPageWidget", "Make every moment clear")));
        svg.replace("{{ocr}}",
                    translated(QT_TRANSLATE_NOOP("AboutPageWidget", "Text recognition")));
        svg.replace("{{pixels}}", translated(QT_TRANSLATE_NOOP("AboutPageWidget",
                                                               "Turn pixels into usable text")));
        svg.replace("{{font}}", font().family().toHtmlEscaped().toUtf8());
        if (scheme.appearance == styles::ThemeAppearance::Dark) {
            // Scene colors complement the dark theme without changing the original brand mark.
            svg.replace("#DDEFFF", "#253E57");
            svg.replace("#F5F9FF", "#253349");
            svg.replace("#D3DEFA", "#485879");
            svg.replace("#B7CDEF", "#374C6A");
            svg.replace("#F8FBFF", "#9BACCD");
            svg.replace("#F3F8FF", "#526684");
            svg.replace("#E5D6FF", "#5B427B");
            svg.replace("#9254DE", "#B58AEC");
            svg.replace("#F3EBFC", "#443357");
            svg.replace("#ECF7E7", "#2C4333");
            svg.replace("#579C33", "#9AC776");
            svg.replace("#57714A", "#ADCE9B");
            svg.replace("#343C4C", "#E1E6F0");
            svg.replace("#34384A", "#E1E6F0");
            svg.replace("#717B8C", "#AEBBD0");
            svg.replace("#6A7890", "#AAB8CF");
            svg.replace("#D9E3EF", "#48566B");
            svg.replace("#EDF1F7", "#3C4A60");
            svg.replace("#E0E6EF", "#48566B");
            svg.replace("#E1E9F2", "#48566B");
            svg.replace("#8AA4BE", "#0B1220");
            svg.replace("fill=\"white\"", "fill=\"#263246\"");
        }
        m_renderer.load(svg);
        m_renderer.setAspectRatioMode(Qt::KeepAspectRatio);
        setAccessibleName(QCoreApplication::translate(
            "AboutPageWidget", "Screenshot selection, annotation tools, and recognized text"));
        update();
    }

  protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        m_renderer.render(&painter, QRectF(rect()));
    }

  private:
    QByteArray m_source;
    QSvgRenderer m_renderer;
};

} // namespace

struct AboutPageWidget::Ui {
    styles::ThemeColorScheme scheme;
    qreal backgroundOpacity = 1.0;
    PageContainerWidget* container = nullptr;
    QVBoxLayout* brandLayout = nullptr;
    QLabel* logo = nullptr;
    QGraphicsDropShadowEffect* logoShadow = nullptr;
    QLabel* productName = nullptr;
    QBoxLayout* versionLayout = nullptr;
    QHBoxLayout* versionNumber = nullptr;
    QLabel* versionPrefix = nullptr;
    QLabel* versionValue = nullptr;
    QLabel* previewBadge = nullptr;
    QBoxLayout* versionActions = nullptr;
    AdButton* copyButton = nullptr;
    AdButton* privacyPolicy = nullptr;
    AdButton* userAgreement = nullptr;
    QTimer* copyFeedbackTimer = nullptr;
    snow_shot::update::UpdateService* updates = nullptr;
    QGridLayout* updateSlot = nullptr;
    QFrame* versionPanel = nullptr;
    QBoxLayout* updateLayout = nullptr;
    QHBoxLayout* statusRow = nullptr;
    QVBoxLayout* statusDetails = nullptr;
    QLabel* updateStatus = nullptr;
    QLabel* updatePercent = nullptr;
    QLabel* updateReason = nullptr;
    QLabel* updateIcon = nullptr;
    AdSpin* updateSpin = nullptr;
    AdProgress* updateProgress = nullptr;
    bool downloading = false;
    QWidget* updateActionRow = nullptr;
    QHBoxLayout* actionLayout = nullptr;
    bool compactActions = false;
    AdButton* updateCheck = nullptr;
    AdButton* updateAction = nullptr;
    AdButton* updateCancel = nullptr;
    QWidget* updateActionBlank = nullptr;
    QStackedLayout* updateActions = nullptr;
    QLabel* linkError = nullptr;
    QBoxLayout* policyLayout = nullptr;
    QLabel* license = nullptr;
    QLabel* copyright = nullptr;
    QLabel* slogan = nullptr;
    int featureColumns = 0;
};

AboutPageWidget::AboutPageWidget(QWidget* parent, UrlOpener urlOpener,
                                 snow_shot::update::UpdateService* updates)
    : QWidget(parent), m_version(QCoreApplication::applicationVersion()),
      m_urlOpener(urlOpener ? std::move(urlOpener) : QDesktopServices::openUrl),
      m_ui(std::make_unique<Ui>()) {
    setObjectName(QStringLiteral("aboutPage"));
    const auto& themeManager = styles::ThemeManager::instance();
    m_ui->scheme = themeManager.themeColorScheme();
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    m_ui->container = new PageContainerWidget(m_ui->scheme.metricAlias, this);
    root->addWidget(m_ui->container);
    auto* content = m_ui->container->contentWidget();
    auto* layout = m_ui->container->contentLayout();
    layout->setSpacing(0);
    layout->addStretch(1);
    m_ui->brandLayout = new QVBoxLayout;
    layout->addLayout(m_ui->brandLayout);
    m_ui->logo = new QLabel(content);
    m_ui->logo->setObjectName(QStringLiteral("aboutLogo"));
    m_ui->logoShadow = new QGraphicsDropShadowEffect(m_ui->logo);
    m_ui->logo->setGraphicsEffect(m_ui->logoShadow);
    m_ui->brandLayout->addWidget(m_ui->logo, 0, Qt::AlignHCenter);
    m_ui->productName = new QLabel(content);
    m_ui->productName->setObjectName(QStringLiteral("aboutProductName"));
    m_ui->productName->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    m_ui->productName->setAlignment(Qt::AlignCenter);
    m_ui->brandLayout->addWidget(m_ui->productName);

    m_ui->versionLayout = new QBoxLayout(QBoxLayout::LeftToRight);
    m_ui->versionLayout->setAlignment(Qt::AlignCenter);
    m_ui->versionNumber = new QHBoxLayout;
    m_ui->versionNumber->setAlignment(Qt::AlignCenter);
    m_ui->versionPrefix = new QLabel(content);
    m_ui->versionPrefix->setObjectName(QStringLiteral("aboutVersionPrefix"));
    m_ui->versionPrefix->setTextFormat(Qt::PlainText);
    m_ui->versionNumber->addWidget(m_ui->versionPrefix);
    m_ui->versionValue = aboutLabel(QStringLiteral("aboutVersionValue"), content);
    m_ui->versionValue->setAlignment(Qt::AlignCenter);
    m_ui->versionValue->setTextInteractionFlags(Qt::TextSelectableByMouse |
                                                Qt::TextSelectableByKeyboard);
    m_ui->versionValue->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Preferred);
    m_ui->versionNumber->addWidget(m_ui->versionValue);
    m_ui->copyButton =
        aboutButton(content, QStringLiteral("aboutCopyVersion"), AdButton::ButtonStyle::Text);
    m_ui->versionNumber->addWidget(m_ui->copyButton);
    m_ui->versionLayout->addLayout(m_ui->versionNumber);
    m_ui->previewBadge = aboutLabel(QStringLiteral("aboutPreviewBadge"), content);
    m_ui->previewBadge->setAlignment(Qt::AlignCenter);
    m_ui->previewBadge->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Maximum);
    versionValue->addWidget(m_ui->previewBadge, 0, Qt::AlignVCenter);
    versionValue->addStretch(1);
    versionText->addLayout(versionValue);
    m_ui->versionLayout->addLayout(versionText, 1);
    m_ui->versionActions = new QBoxLayout(QBoxLayout::LeftToRight);
    m_ui->copyButton = new AdButton(m_ui->versionPanel);
    m_ui->copyButton->setObjectName(QStringLiteral("aboutCopyVersion"));
    m_ui->copyButton->setButtonStyle(AdButton::ButtonStyle::Outline);
    m_ui->copyButton->setSizeClass(AdButton::SizeClass::Small);
    m_ui->copyButton->setFocusPolicy(Qt::StrongFocus);
    m_ui->versionActions->addWidget(m_ui->copyButton);
    m_ui->versionLayout->addLayout(m_ui->versionActions);
    m_ui->bodyLayout->addWidget(m_ui->versionPanel);

    m_ui->updates =
        updates != nullptr ? updates : qApp->findChild<snow_shot::update::UpdateService*>();
    if (m_ui->updates != nullptr) {
        m_ui->versionPanel = new QFrame(content);
        m_ui->versionPanel->setObjectName(QStringLiteral("aboutVersionPanel"));
        m_ui->updateSlot = new QGridLayout;
        m_ui->updateSlot->addWidget(m_ui->versionPanel, 0, 0, Qt::AlignVCenter);
        layout->addLayout(m_ui->updateSlot);
        m_ui->updateLayout = new QBoxLayout(QBoxLayout::LeftToRight, m_ui->versionPanel);
        m_ui->statusRow = new QHBoxLayout;
        m_ui->updateIcon = new QLabel(m_ui->versionPanel);
        m_ui->updateIcon->setObjectName(QStringLiteral("aboutUpdateIcon"));
        m_ui->updateIcon->setAlignment(Qt::AlignCenter);
        m_ui->statusRow->addWidget(m_ui->updateIcon, 0, Qt::AlignVCenter);
        m_ui->updateSpin = new AdSpin(m_ui->versionPanel);
        m_ui->updateSpin->setObjectName(QStringLiteral("aboutUpdateSpin"));
        m_ui->updateSpin->setSizeClass(AdSpin::SizeClass::Small);
        m_ui->statusRow->addWidget(m_ui->updateSpin, 0, Qt::AlignVCenter);

        m_ui->statusDetails = new QVBoxLayout;
        m_ui->updateStatus = aboutLabel(QStringLiteral("aboutUpdateStatus"), m_ui->versionPanel);
        m_ui->updateReason = aboutLabel(QStringLiteral("aboutUpdateReason"), m_ui->versionPanel);
        m_ui->updateProgress = new AdProgress(m_ui->versionPanel);
        m_ui->updateProgress->setObjectName(QStringLiteral("aboutUpdateProgress"));
        m_ui->updateProgress->setType(AdProgress::Type::Line);
        m_ui->updateProgress->setSizeClass(AdProgress::Size::Small);
        m_ui->updateProgress->setStatus(AdProgress::Status::Active);
        // Keep Ant's active highlight, but follow incoming bytes without restarting a tween.
        AdProgress::ComponentTokens progressTokens;
        progressTokens.metrics.animationDurationMs = 0;
        m_ui->updateProgress->setComponentTokens(progressTokens);
        // Keep the track width independent of the number of digits in the readout.
        m_ui->updateProgress->setShowInfo(false);
        m_ui->updateProgress->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        m_ui->statusDetails->addStretch();
        auto* readout = new QHBoxLayout;
        readout->addWidget(m_ui->updateStatus, 1);
        m_ui->updatePercent = new QLabel(m_ui->versionPanel);
        m_ui->updatePercent->setObjectName(QStringLiteral("aboutUpdatePercent"));
        m_ui->updatePercent->setTextFormat(Qt::PlainText);
        m_ui->updatePercent->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        readout->addWidget(m_ui->updatePercent);
        m_ui->statusDetails->addLayout(readout);
        m_ui->statusDetails->addWidget(m_ui->updateReason);
        m_ui->statusDetails->addWidget(m_ui->updateProgress);
        m_ui->statusDetails->addStretch();
        m_ui->statusRow->addLayout(m_ui->statusDetails, 1);
        m_ui->updateLayout->addLayout(m_ui->statusRow, 1);

        m_ui->updateActionRow = new QWidget(m_ui->versionPanel);
        m_ui->actionLayout = new QHBoxLayout(m_ui->updateActionRow);
        m_ui->actionLayout->setContentsMargins(0, 0, 0, 0);
        m_ui->updateCheck = aboutButton(m_ui->updateActionRow, QStringLiteral("aboutUpdateCheck"),
                                        AdButton::ButtonStyle::Text);
        m_ui->updateCheck->setIconRef(outlined::Sync());
        m_ui->updateAction = aboutButton(m_ui->updateActionRow, QStringLiteral("aboutUpdateAction"),
                                         AdButton::ButtonStyle::Outline);
        m_ui->updateCancel = aboutButton(m_ui->updateActionRow, QStringLiteral("aboutUpdateCancel"),
                                         AdButton::ButtonStyle::Outline);
        for (auto* button : {m_ui->updateCheck, m_ui->updateAction, m_ui->updateCancel}) {
            button->setSizeClass(AdButton::SizeClass::Medium);
            m_ui->actionLayout->addWidget(button);
        }
        m_ui->updateActions->setAlignment(m_ui->updateActionRow, Qt::AlignLeft | Qt::AlignVCenter);
        m_ui->updateActions->setAlignment(m_ui->updateCancel, Qt::AlignLeft | Qt::AlignVCenter);
        m_ui->updateLayout->addLayout(m_ui->updateActions);
        connect(m_ui->updates, &snow_shot::update::UpdateService::statusChanged, this,
                &AboutPageWidget::refreshUpdateStatus);
        connect(m_ui->updateCheck, &AdButton::clicked, this, [this] {
            m_ui->updates->check();
        });
        connect(m_ui->updateCancel, &adqt::widgets::AdButton::clicked, m_ui->updates,
                &snow_shot::update::UpdateService::cancel);
        connect(m_ui->updateAction, &adqt::widgets::AdButton::clicked, this, [this] {
            if (m_ui->updates->managedByStore()) {
                openProjectLink(QUrl(QStringLiteral("ms-windows-store://downloadsandupdates")));
                return;
            }
            using snow_shot::update::UpdateState;
            switch (m_ui->updates->status().state) {
            case UpdateState::Available:
                if (m_ui->updates->capabilities().download)
                    m_ui->updates->download();
                else
                    openProjectLink(m_ui->updates->status().downloadUrl);
                break;
            case UpdateState::Ready:
                m_ui->updates->requestRestart();
                break;
            default:
                m_ui->updates->check();
                break;
            }
        });
    }

    m_ui->linkError = aboutLabel(QStringLiteral("aboutLinkError"), m_ui->body);
    m_ui->linkError->setTextInteractionFlags(Qt::TextSelectableByMouse |
                                             Qt::TextSelectableByKeyboard);
    m_ui->linkError->hide();
    m_ui->bodyLayout->addWidget(m_ui->linkError);
    m_ui->footerDivider = new AdDivider(m_ui->body);
    m_ui->footerDivider->setObjectName(QStringLiteral("aboutFooterDivider"));
    m_ui->footerDivider->setDividerSize(AdDivider::Size::Small);
    m_ui->bodyLayout->addWidget(m_ui->footerDivider);
    m_ui->footerLayout = new QBoxLayout(QBoxLayout::LeftToRight);
    auto* footerText = new QVBoxLayout;
    footerText->setSpacing(4);
    auto* community = new QHBoxLayout;
    m_ui->heart = new QLabel(m_ui->body);
    community->addWidget(m_ui->heart, 0, Qt::AlignTop);
    m_ui->community = aboutLabel(QStringLiteral("aboutCommunity"), m_ui->body);
    community->addWidget(m_ui->community, 1);
    m_ui->heart->hide();
    m_ui->community->hide();
    m_ui->license = aboutLabel(QStringLiteral("aboutLicense"), m_ui->body);
    m_ui->license->hide();
    m_ui->userAgreement = new AdButton(m_ui->body);
    m_ui->userAgreement->setObjectName(QStringLiteral("aboutUserAgreement"));
    m_ui->privacyPolicy = new AdButton(m_ui->body);
    m_ui->privacyPolicy->setObjectName(QStringLiteral("aboutPrivacyPolicy"));
    auto* policyLinks = new QHBoxLayout;
    policyLinks->setSpacing(8);
    for (auto* button : {m_ui->userAgreement, m_ui->privacyPolicy}) {
        button->setButtonStyle(AdButton::ButtonStyle::Link);
        button->setIconRef(outlined::Export());
        button->setIconPosition(AdButton::IconPosition::Trailing);
        button->setContentPaddingEnabled(false);
        button->setSizeClass(AdButton::SizeClass::Small);
        button->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
        button->setFocusPolicy(Qt::StrongFocus);
        policyLinks->addWidget(button);
    }
    policyLinks->addStretch();
    footerText->addLayout(policyLinks);
    m_ui->footerLayout->addLayout(footerText, 1);
    auto* legalWidget = new QWidget(m_ui->body);
    auto* legal = new QVBoxLayout(legalWidget);
    legal->setContentsMargins(0, 0, 0, 0);
    legal->setSpacing(4);
    m_ui->copyright = aboutLabel(QStringLiteral("aboutCopyright"), legalWidget);
    m_ui->copyright->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
    legal->addWidget(m_ui->copyright);
    m_ui->slogan = aboutLabel(QStringLiteral("aboutSlogan"), legalWidget);
    m_ui->slogan->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
    legal->addWidget(m_ui->slogan);
    m_ui->footerLayout->addWidget(legalWidget, 0, Qt::AlignTop);
    m_ui->bodyLayout->addLayout(m_ui->footerLayout);
    layout->addWidget(m_ui->body);
    layout->addStretch(1);

    m_ui->policyLayout = new QBoxLayout(QBoxLayout::LeftToRight);
    m_ui->policyLayout->setAlignment(Qt::AlignCenter);
    m_ui->userAgreement =
        aboutButton(content, QStringLiteral("aboutUserAgreement"), AdButton::ButtonStyle::Link);
    m_ui->privacyPolicy =
        aboutButton(content, QStringLiteral("aboutPrivacyPolicy"), AdButton::ButtonStyle::Link);
    for (auto* button : {m_ui->userAgreement, m_ui->privacyPolicy}) {
        button->setContentPaddingEnabled(false);
        button->installEventFilter(this);
        m_ui->policyLayout->addWidget(button, 0, Qt::AlignCenter);
    }
    layout->addLayout(m_ui->policyLayout);
    m_ui->license = aboutLabel(QStringLiteral("aboutLicense"), content);
    m_ui->license->setAlignment(Qt::AlignCenter);
    layout->addWidget(m_ui->license);

    m_ui->copyFeedbackTimer = new QTimer(this);
    m_ui->copyFeedbackTimer->setObjectName(QStringLiteral("aboutCopyFeedbackTimer"));
    m_ui->copyFeedbackTimer->setSingleShot(true);
    m_ui->copyFeedbackTimer->setInterval(2000);
    connect(m_ui->copyButton, &AdButton::clicked, this, [this]() {
        if (!m_version.trimmed().isEmpty()) {
            QApplication::clipboard()->setText(m_version);
            m_ui->copyFeedbackTimer->start();
            refreshCopyButton();
        }
    });
    connect(m_ui->copyFeedbackTimer, &QTimer::timeout, this, &AboutPageWidget::retranslateUi);
    // Community legal destinations are explicit distribution URLs, not localized
    // upstream website routes. Keep their exact URLs and the reduced resource UI.
    connect(m_ui->privacyPolicy, &AdButton::clicked, this,
            [this] { openProjectLink(QUrl(snow_shot::app::distribution::privacyPolicyUrl())); });
    connect(m_ui->userAgreement, &AdButton::clicked, this,
            [this] { openProjectLink(QUrl(snow_shot::app::distribution::userAgreementUrl())); });
    connect(&themeManager, &styles::ThemeManager::themeChanged, this, &AboutPageWidget::applyTheme);
    connect(&adqt::theme::ThemeManager::instance(), &adqt::theme::ThemeManager::themeChanged, this,
            [this] { updateSkinBackgrounds(); });
    applyTheme(m_ui->scheme);
    m_ui->container->scrollArea()->viewport()->installEventFilter(this);
}

AboutPageWidget::~AboutPageWidget() {
    m_ui->container->scrollArea()->viewport()->removeEventFilter(this);
}

void AboutPageWidget::applyTheme(const styles::ThemeColorScheme& scheme) {
    m_ui->scheme = scheme;
    m_ui->backgroundOpacity = styles::mainWindowBackgroundOpacity(this);
    const auto& metric = scheme.metricAlias;
    const auto& colors = scheme.map;
    const QColor violet(scheme.appearance == styles::ThemeAppearance::Dark ? "#b58aec" : "#7052d8");
    m_ui->hero->setTheme(scheme);
    m_ui->heroLayout->setContentsMargins(metric.paddingLG, metric.paddingXXS, metric.paddingSM,
                                         metric.paddingXXS);
    m_ui->heroLayout->setSpacing(metric.paddingXS);
    m_ui->heroCopy->layout()->setSpacing(metric.paddingXS);
    m_ui->identityLayout->setSpacing(metric.paddingSM);
    m_ui->bodyLayout->setContentsMargins(metric.paddingLG, metric.paddingXXS, metric.paddingLG,
                                         metric.paddingXS);
    // Section dividers carry the Ant Design clearance in their own margins; the body only
    // spaces the divider-less junctions so the page keeps its default window height budget.
    m_ui->bodyLayout->setSpacing(0);
    m_ui->featureLayout->setHorizontalSpacing(metric.paddingXS);
    m_ui->featureLayout->setVerticalSpacing(metric.paddingSM);
    m_ui->linkError->setContentsMargins(0, metric.paddingXS, 0, metric.paddingXS);
    m_ui->footerLayout->setSpacing(metric.paddingSM);
    m_ui->versionPanelLayout->setContentsMargins(metric.padding, metric.paddingXXS, metric.padding,
                                                 metric.paddingXS);
    m_ui->versionPanelLayout->setSpacing(metric.paddingXXS);
    m_ui->versionLayout->setSpacing(metric.paddingSM);
    m_ui->versionActions->setSpacing(metric.paddingXS);
    if (m_ui->updateStatus != nullptr) {
        // The version card's stylesheet marks the divider's palette as customized, which would
        // reroute the rail through QPalette::Mid and fill the widget rect. Pin the theme split
        // color and a transparent root explicitly, and budget the card's height with a
        // half-token margin that doubles the updates module's clearance around the rail.
        AdDivider::ComponentTokens dividerTokens;
        dividerTokens.colors.splitColor = colors.colorSplit;
        dividerTokens.metrics.horizontalMarginSmall = metric.paddingXXS;
        m_ui->updateDivider->setComponentTokens(dividerTokens);
        AdDivider::SemanticStyles dividerSemantics;
        dividerSemantics.root.backgroundColor = Qt::transparent;
        m_ui->updateDivider->setSemanticStyles(dividerSemantics);
        m_ui->updateLayout->setSpacing(metric.paddingSM);
        m_ui->updateLayout->itemAt(0)->layout()->setSpacing(metric.paddingXS);
        m_ui->updateActionRow->layout()->setSpacing(metric.paddingXS);
        const int progressHeight = qMax(4, metric.paddingXXS);
        m_ui->updateProgress->setFixedHeight(progressHeight);
    }
    updateBackgroundStyles();
    styleAboutLabel(m_ui->openSource, metric.fontSizeSM - 2, QFont::Normal, violet);
    styleAboutLabel(m_ui->previewBadge, metric.fontSizeSM - 2, QFont::Normal, violet);
    styleAboutLabel(m_ui->productName, metric.fontSizeXL, QFont::DemiBold, colors.colorText);
    styleAboutLabel(m_ui->tagline, metric.fontSizeXL, QFont::DemiBold, colors.colorText);
    styleAboutLabel(m_ui->description, metric.fontSizeSM, QFont::Normal, colors.colorTextSecondary);
    styleAboutLabel(m_ui->versionCaption, metric.fontSizeSM, QFont::Normal,
                    colors.colorTextTertiary);
    styleAboutLabel(m_ui->versionValue, metric.fontSizeLG, QFont::DemiBold, colors.colorText);
    styleAboutLabel(m_ui->community, metric.fontSizeSM, QFont::Normal, colors.colorTextSecondary);
    styleAboutLabel(m_ui->copyright, metric.fontSizeSM, QFont::Normal, colors.colorTextSecondary);
    for (QLabel* label : {m_ui->license, m_ui->slogan}) {
        styleAboutLabel(label, metric.fontSizeSM - 2, QFont::Normal, colors.colorTextTertiary);
    }
    adqt::theme::ThemeOverride legalTheme;
    legalTheme.fontSize = metric.fontSizeSM;
    for (auto* button : {m_ui->userAgreement, m_ui->privacyPolicy}) {
        adqt::theme::ThemeManager::instance().setScopeOverride(button, legalTheme);
        button->setIconSize(QSize(metric.fontSizeSM, metric.fontSizeSM));
    }
    styleAboutLabel(m_ui->linkError, metric.fontSizeSM, QFont::Normal, colors.colorErrorText);
    const int logoSize = metric.controlHeight;
    m_ui->logo->setFixedSize(logoSize, logoSize);
    m_ui->logo->setPixmap(aboutIcon(custom::app::ApplicationIcon(), m_ui->logo->size(), this));
    m_ui->logoShadow->setOffset(0, metric.paddingXXS * devicePixelRatioF());
    m_ui->logoShadow->setBlurRadius(metric.padding * devicePixelRatioF());
    m_ui->logoShadow->setColor(QColor(48, 36, 83, 24));
    m_ui->brandLayout->setSpacing(metric.padding);
    m_ui->brandLayout->setContentsMargins(0, metric.paddingLG, 0, metric.paddingXS);
    for (auto* label : {m_ui->versionPrefix, m_ui->versionValue}) {
        styleAboutLabel(label, metric.fontSize, QFont::Normal, colors.colorTextSecondary);
    }
    retranslateUi();
}

void AboutPageWidget::updateSkinBackgrounds() {
    const qreal opacity = styles::mainWindowBackgroundOpacity(this);
    if (m_ui->backgroundOpacity == opacity) {
        return;
    }
    m_ui->backgroundOpacity = opacity;
    updateBackgroundStyles();
}

void AboutPageWidget::updateBackgroundStyles() {
    const auto& scheme = m_ui->scheme;
    const auto& metric = scheme.metricAlias;
    const auto& colors = scheme.map;
    m_ui->previewBadge->setStyleSheet(
        QStringLiteral("background-color: %1; border-radius: %2px; padding: %3px %4px;")
            .arg(styles::mainWindowBackgroundColor(m_ui->previewBadge, colors.colorPrimaryBg)
                     .name(QColor::HexArgb))
            .arg(metric.borderRadiusSM)
            .arg(metric.lineWidth)
            .arg(metric.paddingXS));
    if (!m_ui->updates) {
        return;
    }
    m_ui->versionPanel->setStyleSheet(
        QStringLiteral("QFrame#aboutVersionPanel { background-color: %1; border-radius: %2px; }")
            .arg(styles::mainWindowBackgroundColor(m_ui->versionPanel, colors.colorFillQuaternary)
                     .name(QColor::HexArgb))
            .arg(metric.borderRadiusLG));
    m_ui->updateProgress->setRailColor(
        styles::mainWindowBackgroundColor(m_ui->updateProgress, colors.colorFillSecondary));
    // Re-polishing the frame can reset its children's palettes during a theme change.
    styleAboutLabel(m_ui->updatePercent, metric.fontSizeSM, QFont::Normal,
                    colors.colorTextSecondary);
    styleAboutLabel(m_ui->updateReason, metric.fontSizeSM, QFont::Normal,
                    colors.colorTextSecondary);
}

void AboutPageWidget::retranslateUi() {
    const bool hasVersion = !m_version.trimmed().isEmpty();
    setAccessibleName(snow_shot::app::edition::isMini
                          ? tr("About %1").arg(snow_shot::app::edition::productName())
                          : tr("About Snow Shot"));
    m_ui->productName->setAccessibleName(snow_shot::app::edition::productName());
    m_ui->logo->setAccessibleName(snow_shot::app::edition::isMini
                                      ? tr("%1 logo").arg(snow_shot::app::edition::productName())
                                      : tr("Snow Shot logo"));
    m_ui->versionPrefix->setText(tr("Version"));
    m_ui->versionValue->setText(hasVersion ? m_version : tr("Unavailable"));
    m_ui->versionValue->setAccessibleName(
        tr("Current version: %1").arg(m_ui->versionValue->text()));
    m_ui->previewBadge->setText(tr("Preview"));
    static const QRegularExpression prerelease(
        QStringLiteral("^\\d+\\.\\d+\\.\\d+-[^+]+(?:\\+.*)?$"));
    m_ui->previewBadge->setVisible(prerelease.match(m_version).hasMatch());
    m_ui->copyButton->setEnabled(hasVersion);
    m_ui->copyButton->setText(m_ui->copyFeedbackTimer->isActive() ? tr("Copied")
                                                                  : tr("Copy version number"));
    m_ui->copyButton->setAccessibleName(tr("Copy version number"));
    m_ui->copyButton->setToolTip(tr("Copy the version number to the clipboard"));
    m_ui->copyButton->setIconRef(m_ui->copyFeedbackTimer->isActive() ? outlined::Check()
                                                                     : outlined::Copy());
    m_ui->community->clear();
    // The full GPL notice remains in LICENSE and the distributed notices.
    m_ui->license->clear();
    m_ui->privacyPolicy->setText(tr("Privacy policy"));
    m_ui->privacyPolicy->setAccessibleName(tr("Privacy policy"));
    m_ui->privacyPolicy->setToolTip(
        QUrl(snow_shot::app::distribution::privacyPolicyUrl()).toDisplayString());
    m_ui->userAgreement->setText(tr("User agreement"));
    m_ui->userAgreement->setAccessibleName(tr("User agreement"));
    m_ui->userAgreement->setToolTip(
        QUrl(snow_shot::app::distribution::userAgreementUrl()).toDisplayString());
    m_ui->copyright->setText(tr("© 2025–2026 mg-chao · © 2026 WXYU71"));
    m_ui->slogan->setText(
        snow_shot::app::edition::isMini
            ? tr("%1 · Make expression clearer").arg(snow_shot::app::edition::productName())
            : tr("Snow Shot · make expression clearer"));
    m_ui->linkError->setText(m_failedUrl.isEmpty()
                                 ? QString()
                                 : tr("Could not open the link. Open %1 in your browser")
                                       .arg(m_failedUrl.toDisplayString()));
    m_ui->linkError->setVisible(!m_failedUrl.isEmpty());
}

void AboutPageWidget::updateLayout() {
    const auto& metric = m_ui->scheme.metricAlias;
    const qreal scale = metric.fontSize / 14.0;
    const int width = m_ui->container->contentWidget()->width();
    const bool wide = width >= qRound(600 * scale);
    m_ui->heroLayout->setDirection(wide ? QBoxLayout::LeftToRight : QBoxLayout::TopToBottom);
    const int availableWidth = std::max(1, width - m_ui->heroLayout->contentsMargins().left() -
                                               m_ui->heroLayout->contentsMargins().right());
    const int artWidth =
        std::min(availableWidth,
                 qRound((wide ? std::clamp(width / scale * 0.29, 170.0, 218.0) : 210.0) * scale));
    const bool tiny = width < qRound(350 * scale);
    m_ui->identityLayout->setDirection(tiny ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
    m_ui->versionLayout->setDirection(wide ? QBoxLayout::LeftToRight : QBoxLayout::TopToBottom);
    const int versionWidth = width - m_ui->bodyLayout->contentsMargins().left() -
                             m_ui->bodyLayout->contentsMargins().right() -
                             m_ui->versionPanelLayout->contentsMargins().left() -
                             m_ui->versionPanelLayout->contentsMargins().right();
    const int versionActionsWidth = m_ui->copyButton->sizeHint().width();
    // An oversized minimum width makes Qt calculate wrapped text heights at the wrong width.
    // Stack the version actions before they can force the shared card wider than its viewport.
    m_ui->versionActions->setDirection(tiny || versionWidth < versionActionsWidth
                                           ? QBoxLayout::TopToBottom
                                           : QBoxLayout::LeftToRight);
    if (m_ui->updateActions != nullptr) {
        const bool stackUpdate =
            tiny || versionWidth < m_ui->updateActions->sizeHint().width() + qRound(220 * scale);
        m_ui->updateLayout->setDirection(stackUpdate ? QBoxLayout::TopToBottom
                                                     : QBoxLayout::LeftToRight);
    }
    m_ui->footerLayout->setDirection(wide ? QBoxLayout::LeftToRight : QBoxLayout::TopToBottom);
    m_ui->copyright->setWordWrap(!wide);
    m_ui->slogan->setWordWrap(!wide);
    const auto footerAlign = wide ? Qt::AlignRight | Qt::AlignTop : Qt::AlignLeft | Qt::AlignTop;
    m_ui->copyright->setAlignment(footerAlign);
    m_ui->slogan->setAlignment(footerAlign);
    const int featureColumns = wide ? 6 : (tiny ? 2 : 3);
    if (m_ui->featureColumns != featureColumns) {
        for (int i = 0; i < 6; ++i) {
            m_ui->featureLayout->setColumnStretch(i, i < featureColumns ? 1 : 0);
            m_ui->featureLayout->addWidget(m_ui->features[static_cast<size_t>(i)],
                                           i / featureColumns, i % featureColumns);
        }
    }
    // Keep the strip and resource links aligned, allowing space for longer translations.
    const int sideMargin = qMax(0, (width - qMax(32 * metric.fontSize, rowWidth)) / 2);
    const int stripWidth = width - 2 * sideMargin;
    m_ui->resourceLayout->setContentsMargins(sideMargin, m_ui->updates ? metric.paddingXXS : 0,
                                             sideMargin, 0);

    namespace icons = snow_shot::presentation::icons;
    const int wordmarkHeight =
        qBound(1, qFloor(width / icons::kWordmarkAspectRatio), metric.fontSizeHeading3);
    m_ui->productName->setPixmap(icons::renderBrandWordmark(
        wordmarkHeight, m_ui->scheme.map.colorText, devicePixelRatioF()));

    const int copyWidth = m_ui->copyButton->sizeHint().width() + m_ui->versionNumber->spacing();
    const int numberWidth =
        fitVersionLabel(m_ui->versionValue, width - copyWidth, metric.fontSize) + copyWidth;
    const int badgeWidth = m_ui->previewBadge->isHidden()
                               ? 0
                               : fitVersionLabel(m_ui->previewBadge, width, metric.fontSizeSM);
    const int versionWidth = numberWidth + badgeWidth + m_ui->releaseNotes->sizeHint().width() +
                             m_ui->versionDivider->sizeHint().width() +
                             3 * m_ui->versionLayout->spacing();
    const int prefixWidth =
        m_ui->versionPrefix->sizeHint().width() + m_ui->versionNumber->spacing();
    m_ui->versionPrefix->setVisible(!m_version.trimmed().isEmpty() &&
                                    versionWidth + prefixWidth <= width);
    m_ui->versionDivider->setVisible(versionWidth <= width);
    m_ui->versionLayout->setDirection(versionWidth <= width ? QBoxLayout::LeftToRight
                                                            : QBoxLayout::TopToBottom);
    if (m_ui->updates) {
        // Use the same breakpoint for every state, including the longest translated actions.
        m_ui->updateSlot->setContentsMargins(sideMargin, 0, sideMargin, 0);
        const int panelWidth = stripWidth - 2 * metric.padding;
        const bool compact = panelWidth < 19 * metric.fontSize;
        if (m_ui->compactActions != compact) {
            m_ui->compactActions = compact;
            refreshUpdateStatus();
        }
        const auto fm = m_ui->updateStatus->fontMetrics();
        const int recheck = m_ui->updateCheck->sizeHint().width() + m_ui->actionLayout->spacing();
        const int actionWidth =
            std::max({fm.horizontalAdvance(tr("Check for updates")),
                      fm.horizontalAdvance(tr("Restart and update")),
                      fm.horizontalAdvance(tr("Cancel download")),
                      fm.horizontalAdvance(tr("Open Microsoft Store")),
                      fm.horizontalAdvance(tr("Download update")) + recheck,
                      fm.horizontalAdvance(tr("View update details")) + recheck}) +
            2 * metric.controlPaddingHorizontal + metric.fontSize + metric.paddingXS;
        const int textWidth = panelWidth - m_ui->updateIcon->width() - m_ui->statusRow->spacing();
        const bool stacked =
            textWidth < actionWidth + m_ui->updateLayout->spacing() + 11 * metric.fontSize;
        const int inset = stacked ? metric.paddingSM : metric.padding;
        const int vertical = stacked ? metric.paddingSM : metric.paddingXS;
        m_ui->updateLayout->setContentsMargins(inset, vertical, inset, vertical);
        m_ui->updateLayout->setDirection(stacked ? QBoxLayout::TopToBottom
                                                 : QBoxLayout::LeftToRight);
        for (auto* button : {m_ui->updateAction, m_ui->updateCancel}) {
            button->setSizePolicy(stacked ? QSizePolicy::Expanding : QSizePolicy::Maximum,
                                  QSizePolicy::Fixed);
        }
        // Let a wrapped explanation use the gaps above and below the strip before moving
        // the logo or links. Stacked actions keep their space even while checking.
        const int statusHeight =
            qMax(2 * metric.controlHeight, 3 * fm.lineSpacing()) + (compact ? metric.paddingSM : 0);
        const int actionHeight =
            stacked ? m_ui->updateLayout->spacing() + m_ui->updateAction->sizeHint().height() : 0;
        const int stripHeight = statusHeight + actionHeight;
        m_ui->updateSlot->setRowMinimumHeight(0, stripHeight + 2 * metric.padding);
        m_ui->versionPanel->setMinimumHeight(stripHeight);
    }
    int artHeight = qRound(artWidth * 340.0 / 460.0);
    if (wide) {
        // The scroll area uses the content's preferred height. Budget decorative artwork
        // against the viewport so changes in text metrics do not force unnecessary scrolling.
        const int bodyHeight = m_ui->body->hasHeightForWidth() ? m_ui->body->heightForWidth(width)
                                                               : m_ui->body->sizeHint().height();
        const int copyWidth = qMax(1, availableWidth - artWidth - m_ui->heroLayout->spacing());
        const int copyHeight = m_ui->heroCopy->hasHeightForWidth()
                                   ? m_ui->heroCopy->heightForWidth(copyWidth)
                                   : m_ui->heroCopy->sizeHint().height();
        const auto margins = m_ui->heroLayout->contentsMargins();
        const int availableHeight = m_ui->container->scrollArea()->viewport()->height() -
                                    bodyHeight - margins.top() - margins.bottom();
        artHeight = qMin(artHeight, qMax(copyHeight, availableHeight));
    }
    m_ui->artwork->setFixedSize(artWidth, artHeight);
}

void AboutPageWidget::openProjectLink(const QUrl& url) {
    m_failedUrl = m_urlOpener(url) ? QUrl() : url;
    refreshLinkError();
    if (!m_failedUrl.isEmpty()) {
        // Let the newly visible error take its place in the responsive layout before scrolling.
        QTimer::singleShot(0, this, [this]() {
            if (!m_failedUrl.isEmpty()) {
                m_ui->container->scrollArea()->ensureWidgetVisible(m_ui->linkError);
            }
        });
    }
}

void AboutPageWidget::refreshUpdateStatus() {
    if (m_ui->updates == nullptr || m_ui->updateStatus == nullptr) {
        return;
    }
    using snow_shot::update::UpdateState;
    const auto& status = m_ui->updates->status();
    const bool storeManaged = m_ui->updates->managedByStore();
    const auto& colors = m_ui->scheme.map;
    const auto& metric = m_ui->scheme.metricAlias;
    QColor statusColor = colors.colorTextSecondary;
    QColor iconColor = colors.colorPrimary;
    auto statusIcon = outlined::InfoCircle();
    auto actionIcon = outlined::Sync();
    QString text;
    const QString checkAction = tr("Check for updates");
    QString action = checkAction;
    QString compactAction = tr("Check");
    switch (status.state) {
    case UpdateState::Unavailable:
        iconColor = statusColor = colors.colorTextSecondary;
        text = status.error.isEmpty() ? tr("Automatic updates are unavailable for this copy")
                                      : status.error;
        break;
    case UpdateState::Idle:
        statusIcon = outlined::CloudDownload();
        text = status.version.isEmpty() ? tr("Software updates") : tr("You are up to date");
        if (!status.version.isEmpty()) {
            statusIcon = outlined::CheckCircle();
            iconColor = colors.colorSuccess;
        }
        break;
    case UpdateState::Checking:
        text = tr("Checking for updates…");
        break;
    case UpdateState::Available:
        text = tr("Update available: %1").arg(status.version);
        statusIcon = outlined::CloudDownload();
        if (m_ui->updates->capabilities().download) {
            action = tr("Download update");
            compactAction = tr("Download");
            actionIcon = outlined::Download();
        } else {
            action = tr("View update details");
            compactAction = tr("Details");
            actionIcon = outlined::Export();
        }
        break;
    case UpdateState::Downloading:
        statusIcon = outlined::CloudDownload();
        break;
    case UpdateState::Verifying:
        text = tr("Verifying update…");
        break;
    case UpdateState::Ready:
        text = m_ui->updates->installsOnQuit()
                   ? tr("Update %1 will install when you quit").arg(status.version)
                   : tr("Ready to install %1").arg(status.version);
        action = tr("Restart and update");
        compactAction = tr("Restart");
        statusIcon = outlined::CheckCircle();
        actionIcon = outlined::Reload();
        iconColor = colors.colorSuccess;
        break;
    case UpdateState::Applying:
        text = tr("Preparing to restart and update…");
        break;
    case UpdateState::Failed:
        text = tr("Update failed");
        statusIcon = outlined::ExclamationCircle();
        iconColor = colors.colorError;
        statusColor = colors.colorErrorText;
        break;
    }
    if (storeManaged) {
        text = tr("Updates are managed by Microsoft Store");
        action = tr("Open Microsoft Store");
        compactAction = tr("Microsoft Store");
        statusIcon = outlined::InfoCircle();
        actionIcon = outlined::Link();
        iconColor = statusColor = colors.colorTextSecondary;
    }
    if (!status.error.isEmpty() && status.state == UpdateState::Ready) {
        statusIcon = outlined::ExclamationCircle();
        iconColor = colors.colorWarning;
        statusColor = colors.colorWarningText;
    }
    styleAboutLabel(m_ui->updateStatus, metric.fontSize, QFont::Normal, statusColor);
    m_ui->downloading = !storeManaged && status.state == UpdateState::Downloading;
    const bool hasProgress = m_ui->downloading && status.total > 0;
    const bool busy =
        !storeManaged &&
        (status.state == UpdateState::Checking || status.state == UpdateState::Verifying ||
         status.state == UpdateState::Applying || (m_ui->downloading && status.total <= 0));
    m_ui->updateSpin->setVisible(busy);
    m_ui->updateIcon->setVisible(!busy);
    if (!busy) {
        m_ui->updateIcon->setPixmap(
            aboutIcon(statusIcon, m_ui->updateIcon->size(), this, iconColor));
    }
    const bool showReason =
        !storeManaged && !status.error.isEmpty() &&
        (status.state == UpdateState::Failed || status.state == UpdateState::Ready);
    m_ui->updateReason->setText(showReason ? status.error : QString());
    m_ui->updateReason->setVisible(showReason);
    m_ui->updatePercent->setVisible(hasProgress);
    if (m_ui->downloading) {
        m_ui->updateProgress->setAccessibleName(tr("Update download progress"));
        refreshDownloadProgress();
    } else {
        m_ui->updateStatus->setText(text);
        m_ui->updateStatus->setAccessibleName(text);
    }
    m_ui->updateProgress->setVisible(hasProgress);
    const QString detail = status.state == UpdateState::Ready && m_ui->updates->installsOnQuit()
                               ? tr("Update %1 is ready. It will install after you quit and be "
                                    "available on your next launch")
                                     .arg(status.version)
                               : QString();
    m_ui->updateStatus->setToolTip(showReason ? status.error : detail);
    m_ui->updateStatus->setAccessibleDescription(m_ui->updateStatus->toolTip());
    const auto setActionState = [this](AdButton* button, bool visible, bool enabled) {
        // Keep Tab navigation at the update status. Hiding or disabling a focused
        // button would otherwise advance focus to the website link.
        if ((!visible || !enabled) && button->hasFocus()) {
            m_ui->updateStatus->setFocus(Qt::OtherFocusReason);
        }
        button->setVisible(visible);
        button->setEnabled(enabled);
    };
    const bool canCheck = m_ui->updates->canCheck();
    m_ui->updateCheck->setToolTip(checkAction);
    m_ui->updateCheck->setAccessibleName(checkAction);
    setActionState(m_ui->updateCheck, !storeManaged && status.state == UpdateState::Available,
                   canCheck);
    m_ui->updateAction->setText(m_ui->compactActions ? compactAction : action);
    m_ui->updateAction->setAccessibleName(action);
    m_ui->updateAction->setIconRef(actionIcon);
    const bool primaryAction =
        status.state == UpdateState::Available || status.state == UpdateState::Ready;
    m_ui->updateAction->setButtonStyle(primaryAction ? AdButton::ButtonStyle::Solid
                                                     : AdButton::ButtonStyle::Outline);
    m_ui->updateAction->setAccentRole(primaryAction ? AdButton::AccentRole::Primary
                                                    : AdButton::AccentRole::Neutral);
    // A helper launch failure also reports Unavailable, but can be retried manually.
    const bool checkState = status.state == UpdateState::Idle ||
                            status.state == UpdateState::Failed ||
                            (status.state == UpdateState::Unavailable && !status.error.isEmpty());
    const bool showAction = storeManaged || primaryAction || (checkState && canCheck);
    setActionState(m_ui->updateAction, showAction, showAction);
    m_ui->updateAction->setToolTip(storeManaged
                                       ? QStringLiteral("ms-windows-store://downloadsandupdates")
                                       : (m_ui->compactActions ? action : QString()));
    const auto cancel = tr("Cancel download");
    m_ui->updateCancel->setText(m_ui->compactActions ? tr("Cancel") : cancel);
    m_ui->updateCancel->setAccessibleName(cancel);
    m_ui->updateCancel->setToolTip(m_ui->compactActions ? cancel : QString());
    const bool cancelable = m_ui->downloading && m_ui->updates->canCancel();
    setActionState(m_ui->updateCancel, cancelable, true);
    m_ui->updateActionRow->setVisible(cancelable || showAction);
}

void AboutPageWidget::refreshDownloadProgress() {
    const auto& status = m_ui->updates->status();
    const bool known = status.total > 0;
    const qint64 bytes = known ? std::clamp(status.received, qint64{0}, status.total) : 0;
    constexpr qint64 bytesPerMB = 1024 * 1024;
    const auto received = bytes / bytesPerMB;
    const auto total = status.total / bytesPerMB;
    const QString description = total > 0 ? tr("Downloading %1 of %2 MB").arg(received).arg(total)
                                          : tr("Downloading update…");
    // Keep the readout on one line as the total becomes known and the digit count grows.
    const QString text =
        (m_ui->compactActions || total >= 1000)
            ? (total > 0 ? tr("%1 / %2 MB").arg(received).arg(total) : tr("Downloading…"))
            : description;
    if (text != m_ui->updateStatus->text()) {
        m_ui->updateStatus->setText(text);
    }
    if (description != m_ui->updateStatus->accessibleName()) {
        m_ui->updateStatus->setAccessibleName(description);
    }
    if (known) {
        m_ui->updateProgress->setPercent(100.0 * static_cast<double>(bytes) /
                                         static_cast<double>(status.total));
        m_ui->updatePercent->setText(m_ui->updateProgress->formattedText());
    }
}

bool AboutPageWidget::event(QEvent* event) {
    if (m_ui && event->type() == QEvent::LanguageChange) {
        retranslateUi();
    } else if (m_ui && event->type() == QEvent::DevicePixelRatioChange) {
        applyTheme(m_ui->scheme);
    }
    return QWidget::event(event);
}

bool AboutPageWidget::eventFilter(QObject* watched, QEvent* event) {
    if (event->type() == QEvent::Resize && watched == m_ui->container->scrollArea()->viewport()) {
        updateLayout();
    } else if (event->type() == QEvent::Enter || event->type() == QEvent::Leave) {
        if (auto* link = qobject_cast<AdButton*>(watched)) {
            link->setAccentRole(event->type() == QEvent::Enter ? AdButton::AccentRole::Primary
                                                               : AdButton::AccentRole::Neutral);
        }
    }
    return QWidget::eventFilter(watched, event);
}
