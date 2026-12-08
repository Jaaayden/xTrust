#ifndef APPSETTINGSWINDOW_H
#define APPSETTINGSWINDOW_H

#include <QDialog>
#include <QStringList>

class ProfileService;
class QLabel;
class QListWidget;
class QPushButton;
class ToggleSwitch;

class AppSettingsWindow : public QDialog
{
    Q_OBJECT

public:
    explicit AppSettingsWindow(
        ProfileService *profileService,
        QWidget *parent = nullptr
    );

    ~AppSettingsWindow() override;

    void refreshProfilesList();

signals:
    void settingsApplied();
    void profilesImported(const QStringList &importedIds);
    void clearSystemProxyRequested();

private:
    void buildUi();
    void applyColorScheme(Qt::ColorScheme scheme);
    void loadSettings();
    void applySettings();
    void updateSelectionControls();
    QStringList checkedProfileIds() const;
    void exportProfiles(const QStringList &profileIds, const QString &defaultFileBaseName);
    void exportSelectedProfiles();
    void exportAllProfiles();
    void importProfiles();

    ProfileService *profileService = nullptr;

    ToggleSwitch *autoStartSwitch = nullptr;
    ToggleSwitch *silentStartSwitch = nullptr;
    ToggleSwitch *checkUpdateAfterStartSwitch = nullptr;
    ToggleSwitch *showTrayIconSwitch = nullptr;
    ToggleSwitch *showDockIconSwitch = nullptr;
    ToggleSwitch *suppressProxyOverrideWarningSwitch = nullptr;
    QPushButton *clearSystemProxyButton = nullptr;
    QPushButton *openLogDirectoryButton = nullptr;

    QListWidget *backupProfileListWidget = nullptr;
    QLabel *selectionSummaryLabel = nullptr;
    QPushButton *selectAllProfilesButton = nullptr;
    QPushButton *clearSelectionButton = nullptr;
    ToggleSwitch *includeSecretsSwitch = nullptr;
    QPushButton *importProfilesButton = nullptr;
    QPushButton *exportSelectedButton = nullptr;
    QPushButton *exportAllButton = nullptr;

    QPushButton *cancelButton = nullptr;
    QPushButton *applyButton = nullptr;
    QPushButton *okButton = nullptr;
};

#endif // APPSETTINGSWINDOW_H
