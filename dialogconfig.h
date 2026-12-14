#ifndef DIALOGCONFIG_H
#define DIALOGCONFIG_H

#include "llamaworker.h"
#include <QDialog>
#include <QStandardItemModel>
#include <qsettings.h>

namespace Ui {
class DialogConfig;
}

class ResizeEventFilter : public QObject
{
public:
    ResizeEventFilter(QObject *parent, std::function<void()> callback);

protected:
    bool eventFilter(QObject *obj, QEvent *event) override;

private:
    std::function<void()> m_callback;
};

class QPlainTextEdit;
class QComboBox;

class DialogConfig : public QDialog
{
    Q_OBJECT

public:
    explicit DialogConfig(QWidget *parent = nullptr);
    ~DialogConfig();

    LlamaWorker::Params params() const;

    void setDevices(const QStringList &devices);
    QStringList selectedDevices() const;

    QString systemPrompt() const;

    QString modelPath() const;

    void refreshModelStatus();
    static void refreshWeightsStatus(QComboBox *cb);

    void loadSettings();
    void saveSettings();

    QSettings* settings();

    LlamaWorker::Params updateParams() const;

signals:
    void sendWeights(QString, QStringList);

private slots:
    void on_buttonBox_accepted();

    void on_tbtSelect_clicked();

    void on_cbPreset_currentIndexChanged(int index);

    void on_pbSavePreset_clicked();

    void on_tbRemovePreset_clicked();

    void on_tbtCleanDead_clicked();

private:
    Ui::DialogConfig *ui;
    QStandardItemModel mDevsModel;
    //LlamaWorker::Params mParams;
    QStringList mDevices;
    QSettings mSetts;
    QStringList mSelectedDevices;
    QVariantMap mSystemPromptPresets;

    void makeToolButton(QPlainTextEdit* plainTextEdit,
                        const QString &text,
                        std::function<void()> fun,
                        const QString &tooltip = {},
                        int X = 0);
};

#endif // DIALOGCONFIG_H
