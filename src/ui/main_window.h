#pragma once

#include "core/device_record.h"
#include "core/initialization_engine.h"
#include <QUrl>

#include <QMainWindow>
#include <QElapsedTimer>
#include <QVector>
#include "adapters/adapter_registry.h"

class QLabel;
class QTableWidget;
class QPushButton;
class QLineEdit;
class QComboBox;
class QProgressBar;
class QTimer;
class DiscoveryService;
class SubnetScanner;
class ReachabilityChecker;
class QWidget;
class DeviceClassifier;

class MainWindow final : public QMainWindow
{
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;
private:
    void buildUi();
    void populateInterfaces();
    QWidget *makeInfoTab(QWidget *parent);
    QWidget *makeMaintenanceTab(QWidget *parent);
    QWidget *makeHistoryTab(QWidget *parent);
    void loadSavedInventory();
    void saveInventoryRecord(const DeviceRecord &device);
    void persistOperationHistory();
    void recordOperation(const QString &operation, const QString &target, const QString &outcome, const QString &details);
    void refreshOperationHistory();
    void exportDiagnosticBundle();
    void updateStatus(const QString &message);
    void updateDeviceSummary();
    void upsertDevice(DeviceRecord device);
    void addManualDevice();
    void planDifferentSubnetRecovery();
    void openSelectedWebInterface();
    void openSelectedLiveView();
    QUrl selectedCameraWebUrl() const;
    void applyFilters();
    void editSelectedLabel();
    AdapterRegistry adapterRegistry_;
    InitializationAdapterRegistry activationAdapterRegistry_;
    InitializationEngine initializationEngine_{adapterRegistry_, activationAdapterRegistry_};
    DiscoveryService *discovery_{nullptr};
    SubnetScanner *subnetScanner_{nullptr};
    QTableWidget *deviceTable_{nullptr};
    QTableWidget *historyTable_{nullptr};
    QTableWidget *savedInventoryTable_{nullptr};
    QVector<DeviceRecord> savedInventory_;
    QLabel *statusLabel_{nullptr};
    QProgressBar *operationProgress_{nullptr};
    QLabel *summaryLabel_{nullptr};
    QLabel *scanProgressLabel_{nullptr};
    QLabel *inventoryEmptyState_{nullptr};
    QLabel *deviceCountValue_{nullptr};
    QLabel *liveCountMetric_{nullptr};
    QLabel *reachableMetric_{nullptr};
    QLabel *unreachableMetric_{nullptr};
    QLabel *cameraMetric_{nullptr};
    QPushButton *scanButton_{nullptr};
    QPushButton *subnetScanButton_{nullptr};
    QPushButton *subnetRecoveryButton_{nullptr};
    QPushButton *reachabilityButton_{nullptr};
    ReachabilityChecker *reachabilityChecker_{nullptr};
    QLineEdit *searchEdit_{nullptr};
    QComboBox *interfaceSelector_{nullptr};
    QComboBox *manufacturerFilter_{nullptr};
    QComboBox *deviceTypeFilter_{nullptr};
    QComboBox *statusFilter_{nullptr};
    int sortColumn_{-1};
    bool sortAscending_{true};
    QLabel *deviceDetailsLabel_{nullptr};
    QLabel *selectedDeviceSummary_{nullptr};
    QLabel *selectedNetworkSummary_{nullptr};
    QLabel *localNetworkSummary_{nullptr};
    QLabel *firmwareStatusSummary_{nullptr};
    void updateSelectedDevicePanel();
    void updateLocalNetworkSummary();
    int selectedDeviceRow() const;
    void updateDeviceDetailsProfile(int row);
    void startNextBulkIpv4Configuration();
    struct BulkIpv4Target { DeviceRecord device; QString address; QString subnetMask; QString gateway; };
    QVector<BulkIpv4Target> bulkIpv4Queue_;
    int bulkIpv4Next_{0};
    int bulkIpv4Succeeded_{0};
    int bulkIpv4Failed_{0};
    bool bulkIpv4Running_{false};
    bool bulkIpv4PreflightRunning_{false};
    QPushButton *addDeviceButton_{nullptr};
    QPushButton *initializeSelectedButton_{nullptr};
    QPushButton *openWebButton_{nullptr};
    QPushButton *refreshDeviceButton_{nullptr};
    QTimer *interfaceRefreshTimer_{nullptr};
    QTimer *liveExpiryTimer_{nullptr};
    QString interfaceInventoryFingerprint_;
    QString lastScanScopeSummary_;
    QString scanPhase_{QStringLiteral("Fast discovery")};
    QElapsedTimer scanElapsedTimer_;
    DeviceRecord pendingCameraVerification_;
    bool pendingCameraVerificationActive_{false};
    bool pendingCameraIdentityMatched_{false};
    quint64 pendingCameraVerificationGeneration_{0};
};
