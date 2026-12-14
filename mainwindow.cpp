#include "mainwindow.h"
#include "./ui_mainwindow.h"
#include "closebuttondelegate.h"

#include <QDialog>
#include <QFileDialog>
#include <QColorDialog>
#include <QSettings>
#include <QFileInfo>
#include <QTextEdit>
#include <QTextCursor>
#include <QLineEdit>
#include <QPushButton>
#include <QMessageBox>
#include <QVBoxLayout>
#include <QHBoxLayout>

#include "dlgstyle.h"

class DialogSession: public QDialog{
public:
    explicit DialogSession(const QString &name = {}): QDialog(){
        auto hl = new QHBoxLayout;
        auto le = new QLineEdit;
        auto pb = new QPushButton("Set");
        hl->addWidget(le);
        hl->addWidget(pb);

        if(!name.isEmpty()) mName = name;
        le->setText(mName);

        connect(pb, &QPushButton::clicked, this, [this, le](){
            mName = le->text();
            accept();
        });

        setLayout(hl);
    }
    QString sessionName() const{
        return mName;
    }
private:
    QString mName{"New Session"};
};

/////////////////////////////

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
    , ui(new Ui::MainWindow)
{
    qRegisterMetaType<Content>("Content");

    ui->setupUi(this);

    ui->pbProgress->setVisible(false);

    //mTextEdit = new QTextEdit;
    //ui->vlTextEdit->addWidget(mTextEdit);
    //ui->vlTextEdit->addWidget(&mChatView);
    ui->pteMsg->installEventFilter(this);

    ui->mainSplitter->setSizes({700, 100});

    connect(&mDlgConfig, &DialogConfig::sendWeights, this, [this](QString w, QStringList ws){
        ui->cbWeights->clear();
        ui->cbWeights->addItems(ws);
        int id = ui->cbWeights->findText(w);
        ui->cbWeights->setCurrentIndex(id);
    });

    mWorker.reset(new LlamaWorker);

    connect(mWorker.get(), &LlamaWorker::sendMessage, this, [this](QString msg){

    }, Qt::QueuedConnection);

    connect(mWorker.get(), &LlamaWorker::sendContent, this, &MainWindow::onSendContent, Qt::QueuedConnection);
    connect(mWorker.get(), &LlamaWorker::sendReasoning, this, &MainWindow::onSendReasoning, Qt::QueuedConnection);

    connect(mWorker.get(), &LlamaWorker::generateFinished, this, &MainWindow::onGenerationFinished, Qt::QueuedConnection);

    connect(mWorker.get(), &LlamaWorker::sendPiece, this, &MainWindow::onSendPiece);
    connect(mWorker.get(), &LlamaWorker::modelLoaded, this, [this](){
        mIsLoading = false;
        onSendStatus("Model loaded", true);
        ui->lbProgress->setText("Model loaded");
        ui->pbProgress->setVisible(false);
    });
    connect(mWorker.get(), &LlamaWorker::modelError, this, [this](){
        mIsLoading = false;
        ui->lbProgress->setText("Model error");
        ui->pbProgress->setVisible(false);
    });
    connect(mWorker.get(), &LlamaWorker::modelUnloaded, this, [this](){
        mIsLoading = false;
        onSendStatus("Model unload", true);
        ui->lbProgress->setText("Model unloaded");
        ui->pbProgress->setVisible(false);
    });
    connect(mWorker.get(), &LlamaWorker::stopGenerated, this, [this](){
        ui->pbSend->setText("Send");
    });
    connect(mWorker.get(), &LlamaWorker::sendStatistics, this, [this](float p, float s){
        ui->statusbar->showMessage(QString("prefill=%1 t/s  |  gen=%2 t/s")
                                   .arg(p, 0, 'f', 1)
                                   .arg(s, 0, 'f', 1));
    });

    connect(&mTimer, &QTimer::timeout, this, &MainWindow::onTimeout);
    mTimer.start(400);

    connect(mWorker.get(), &LlamaWorker::sendStatus, this, &MainWindow::onSendStatus);

    connect(mWorker.get(), &LlamaWorker::sendProgress, this, [this](float val){
        mIsLoading = false;
        ui->lbProgress->setText(QString("%1 %").arg(int(val * 100)));
        ui->pbProgress->setVisible(true);
        ui->pbProgress->setValue(val * 100);
    }, Qt::QueuedConnection);

    ui->lvTabs->setModel(&mTabModel);

    loadSettings();

    updateTabs();

    mDlgConfig.setDevices(mWorker->getDevices());

    ui->leftSplitter->setSizes({100, 500});
    //onAppendMessage("Test Messsage");
    //onSendPiece("Test Answer\n");
    QPalette pal = ui->lvTabs->palette();
    auto col = pal.color(QPalette::Base);
    col = col.lighter();
    pal.setColor(QPalette::AlternateBase, col);
    ui->lvTabs->setPalette(pal);

    QString style = QString(R"(
    QListView {
        background-color: %1;
        color: %2;
        border: none;
        outline: none;
    }

    QListView::item {
        background-color: %1;
        color: %2;
        border: 1px solid transparent;
        border-radius: 5px;
        padding: 0px 10px;
    }

    QListView::item:hover {
        background-color: %4;
    }

    QListView::item:selected {
        background-color: %5;
        color: %6;
        border: 1px solid %3;
    }
    QListView {
        border-right: none;
    }

    QListView::item:selected {
        border-right: 1px solid #ffffff;
    }
    )")
    .arg(pal.color(QPalette::Window).name())
    .arg(pal.color(QPalette::Text).name())
    .arg(pal.color(QPalette::Mid).name())
    .arg(pal.color(QPalette::AlternateBase).name())
    .arg(pal.color(QPalette::Midlight).name())
    .arg(pal.color(QPalette::HighlightedText).name());

    auto *delegate = new CloseButtonDelegate(ui->lvTabs);
    ui->lvTabs->setItemDelegate(delegate);

    connect(delegate, &CloseButtonDelegate::closeRequested, this, &MainWindow::onCloseItemRequested);

    ui->gridLayout->addWidget(&mContextIndicator, 1, 2);

    ui->lvTabs->setStyleSheet(style);

    ui->swChats->setStyleSheet("background: transparent; border-radius: 5px;");

    // makeToolButton(mTextEdit, "❌", [this](){
    //     if(mWorker){
    //         mWorker->clearMessage();
    //     }
    //     mTextEdit->clear();
    // }, "Clear", 0);
}

MainWindow::~MainWindow()
{
    saveSettings();

    mWorker.reset();
    delete ui;
}

bool MainWindow::eventFilter(QObject *watched, QEvent *event)
{
    if(ui->pteMsg == watched && event->type() == QEvent::KeyPress){
        auto *key = static_cast<QKeyEvent*>(event);
        if(key && (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter)
            && (key->modifiers() & Qt::ShiftModifier) == 0){
            sendMessage();
            return true;
        }
    }
    return QMainWindow::eventFilter(watched, event);
}

void MainWindow::sendMessage()
{
    if(mChatWidgets.empty()) return;

    if(!mWorker) return;
    if(mWorker->isGen()){
        mWorker->stopGenerate();
        ui->pbSend->setText("Send");
        return;
    }

    auto msg = ui->pteMsg->toPlainText();
    if(msg.isEmpty()){
        onSendStatus("Message is empty", false);
        ui->pbSend->setText("Send");
        return;
    }
    auto sys = mDlgConfig.systemPrompt();

    mSessionId = mCurrentSessionId;
    mSendEpoch = mWorker->contextEpoch();

    onAppendMessage(msg);

    QMetaObject::invokeMethod(mWorker.get(), "addNewMessage", Qt::QueuedConnection,
                              Q_ARG(QString, sys),
                              Q_ARG(QString, msg));

    ui->pteMsg->clear();

    ui->pbSend->setText("Stop");
}

void MainWindow::on_pbLoad_clicked()
{
    if(!mWorker) return;

    LlamaWorker::Params params = mDlgConfig.params();

    QString modelpath = ui->cbWeights->currentText();

    onSendStatus("Model loading...", true);
    mIsLoading = true;
    mLoadingCnt = {};

    QMetaObject::invokeMethod(mWorker.get(), "loadModel", Qt::QueuedConnection,
                              Q_ARG(QString, modelpath),
                              Q_ARG(LlamaWorker::Params, params));
}

void MainWindow::on_pbUnload_clicked()
{
    if(mWorker)
        QMetaObject::invokeMethod(mWorker.get(), "unloadModel", Qt::QueuedConnection);
}

void MainWindow::onSendStatus(QString msg, bool ok)
{
    QString html, font;
    if(ok){
        font = "<span style='color:green;'>[System]> %1</span><br>";
    }else{
        font = "<span style='color:red;'>[System]> %1</span><br>";
    }
    html = font.arg(msg);
    //mCurrentContent[mSessionId].insertHtml(html);
    if(mSessionId == mCurrentSessionId){
        //mTextEdit->moveCursor(QTextCursor::End);
        //mTextEdit->insertHtml(html);
    }
    ui->statusbar->setStyleSheet(ok? "color: green;" : "color: red;");
    ui->statusbar->showMessage(msg);
}

void MainWindow::onSendPiece(QString piece)
{
    if(mWorker){
        mContextIndicator.setProgress(mWorker->contextProgress());
    }
    //mCurrentContent[mSessionId].insertPlainText(piece);
    if(mCurrentSessionId == mSessionId){
        //mTextEdit->moveCursor(QTextCursor::End);
        //mTextEdit->insertPlainText(piece);
    }
}

void MainWindow::onTimeout()
{
    if(mWorker && mWorker->isLoading() && mIsLoading){
        mLoadingCnt = (mLoadingCnt + 1) % 4;
        QString spt = QString(".").repeated(mLoadingCnt);
        ui->lbProgress->setText("Model loading" + spt);
        ui->pbProgress->setVisible(false);
    }
}

void MainWindow::onAppendMessage(const QString &msg)
{
    if(msg.isEmpty()){
        onSendStatus("Message is empty", false);
        return;
    }
    if(!mChatWidgets.count(mCurrentSessionId)) return;

    //auto res = "<span style='color:#aea;'><i>[User]> " + msg + "</i></span><br>";
    //mTextEdit->moveCursor(QTextCursor::End);
    //mTextEdit->insertHtml(res);
    mChatWidgets.at(mCurrentSessionId)->addUser(msg);
    //mCurrentContent[mSessionId].insertHtml(res);
}

void MainWindow::on_pbSend_clicked()
{
    sendMessage();
}

void MainWindow::loadSettings()
{
    mDlgConfig.settings()->remove("tabs_list_v");

    auto tabsList = mDlgConfig.settings()->value("tabs_list_v2").toList();

    auto styleBa = mDlgConfig.settings()->value("chat_style").toByteArray();

    int64_t firstSId{-1};
    for(const auto &v: tabsList){
        auto c = v.value<Content>();
        if(firstSId < 0){
            firstSId = c.sess_id;
        }
        auto *item = new QStandardItem(c.caption);
        item->setData(c.sess_id);
        mTabModel.appendRow(item);
        int id = mTabModel.rowCount() - 1;
        auto *cw = addNewSession(std::move(c));
        if(cw && !styleBa.isEmpty())
            cw->setFromJsonStyle(styleBa);
        //mCurrentContent[id] = c;
    }
    if(firstSId >= 0){
        loadItem(firstSId);
    }

    mDlgConfig.loadSettings();
}

void MainWindow::saveSettings()
{
    QList<QVariant> tabs;
    QByteArray styleBa;
    for(const auto &kv: mChatWidgets){
        auto *item = kv.second;
        if(item){
            tabs.append(QVariant::fromValue<Content>(item->content()));
            if(styleBa.isEmpty())
                styleBa = item->toJsonStyleBA();
        }
    }

    mDlgConfig.settings()->setValue("chat_style", styleBa);

    mDlgConfig.settings()->setValue("tabs_list_v2", tabs);

    mDlgConfig.saveSettings();
    mDlgConfig.settings()->sync();
}

void MainWindow::updateTabs()
{
    if(mTabModel.rowCount() == 0){
        auto name = "New Session";
        Content c = getNewContent(name);
        const int64_t sid = c.sess_id;
        auto *item = new QStandardItem(name);
        item->setData(sid);
        mTabModel.appendRow(item);
        auto index = mTabModel.indexFromItem(mTabModel.item(0));
        ui->lvTabs->setCurrentIndex(index);
        addNewSession(std::move(c));
        mCurrentSessionId = sid;
    }else{
        auto *item = mTabModel.item(0, 0);
        ui->lvTabs->setCurrentIndex(mTabModel.index(0, 0));
        loadItem(item->data().toLongLong());
    }
}

void MainWindow::loadItem(int64_t sessId)
{
    if(mChatWidgets.count(sessId) == 0){
        return;
    }
    auto *item = mChatWidgets.at(sessId);
    if(!item) return;
    int id = ui->swChats->indexOf(item);
    if(id < 0) return;
    ui->swChats->setCurrentIndex(id);
    qDebug() << "sessId" << sessId;
    auto context = item->content().context;
    mWorker->setContext(context);
    mCurrentSessionId = sessId;

    // Content &data = item->content();
    // if(mWorker && !data.empty()){
    //     mWorker->swapMessages(data.context);
    //     //mTextEdit->document()->setHtml(data.content);
    //     //mTextEdit->setHtml(data.toHtml());
    //     item->chat().setFromJson(data.json);
    // }
}

void MainWindow::makeToolButton(QWidget *widget,
                                const QString &text, std::function<void ()> fun,
                                const QString &tooltip, int X)
{
    auto *button = new QToolButton(widget);
    button->setText(text);
    // button->setIcon(style()->standardIcon(
    //     QStyle::SP_MessageBoxInformation));
    button->setToolTip(tooltip);
    button->setAutoRaise(true);
    button->setFixedSize(24, 24);

    button->setStyleSheet(R"(
    QToolButton {
        background: transparent;
        border: none;
    }
    QToolButton:hover {
        background: rgba(128, 128, 128, 40);
        border-radius: 4px;
    }
    QToolButton:pressed {
        background: rgba(128, 128, 128, 80);
    }
)");

    QObject::connect(button, &QToolButton::clicked, this, [this, fun]() {
        // Your action here
        if(fun){
            fun();
        }
    });

    auto updatePosition = [widget, button, X]() {
        button->move(widget->width() - button->width() - 8 - X, 4);
        button->raise();
    };

    // QObject::connect(plainTextEdit, &QTextEdit::textChanged,
    //                  this, updatePosition); // Optional; not needed for resizing.

    auto *filter = new ResizeEventFilter(
        widget, updatePosition);

    widget->installEventFilter(filter);

    updatePosition();
}

void MainWindow::setUserStyle(const Style &s)
{
    for(auto& v: mChatWidgets){
        v.second->setUserStyle(s);
    }
}

Style MainWindow::userStyle() const
{
    for(auto& v: mChatWidgets){
        return v.second->userStyle();
    }
    return {};
}

void MainWindow::setReasoningStyle(const Style &s)
{
    for(auto& v: mChatWidgets){
        v.second->setReasoningStyle(s);
    }
}

Style MainWindow::reasoningStyle() const
{
    for(auto& v: mChatWidgets){
        return v.second->reasoningStyle();
    }
    return {};
}

void MainWindow::setContentStyle(const Style &s)
{
    for(auto& v: mChatWidgets){
        v.second->setContentStyle(s);
    }
}

Style MainWindow::contentStyle() const
{
    for(auto& v: mChatWidgets){
        return v.second->contentStyle();
    }
    return {};
}

void MainWindow::setBackgroundColor(QColor c)
{
    for(auto& v: mChatWidgets){
        v.second->setBackgroundColor(c);
    }
}

QColor MainWindow::backgroundColor() const
{
    for(auto& v: mChatWidgets){
        return v.second->backgroundColor();
    }
    return Qt::darkGray;
}

void MainWindow::on_tbtConfig_clicked()
{
    mDlgConfig.show();
}

void MainWindow::on_pbNewSession_clicked()
{
    DialogSession dlg;
    if(dlg.exec()){
        auto name = dlg.sessionName();
        auto *item = new QStandardItem(name);
        Content c = getNewContent(name);
        mCurrentSessionId = c.sess_id;
        item->setData(mCurrentSessionId);
        mTabModel.appendRow(item);
        int row = mTabModel.rowCount() - 1;
        ui->lvTabs->setCurrentIndex(mTabModel.index(row, 0));
        addNewSession(std::move(c));
        // while generating: don't touch worker, context is synced in onGenerationFinished
        if(mWorker && !mWorker->isGen())
            QMetaObject::invokeMethod(mWorker.get(), "clearMessage", Qt::QueuedConnection);
        saveSettings();
    }
}

void MainWindow::on_lvTabs_doubleClicked(const QModelIndex &index)
{
    auto *item = mTabModel.itemFromIndex(index);
    if(!item) return;

    const int64_t sessId = item->data().toLongLong();
    DialogSession dlg(item->text());
    if(dlg.exec()){
        auto name = dlg.sessionName();
        item->setText(name);
        auto it = mChatWidgets.find(sessId);
        if(it != mChatWidgets.end() && it->second)
            it->second->content().caption = name;
        saveSettings();
    }
}

void MainWindow::onCloseItemRequested(const QModelIndex &index)
{
    if(!index.isValid()) return;

    const int64_t wId = index.data().toLongLong();
    QTimer::singleShot(10, [this, wId](){
        int row = -1;
        for(int i = 0; i < mTabModel.rowCount(); ++i){
            if(mTabModel.item(i)->data().toLongLong() == wId){
                row = i;
                break;
            }
        }
        if(row < 0 || mChatWidgets.count(wId) == 0) return;

        if(mWorker && mWorker->isGen()){
            onSendStatus("Still working. wait...", false);
            return;
        }

        const bool isCurrent = ui->lvTabs->currentIndex().row() == row;
        if(isCurrent && mTabModel.rowCount() <= 1){
            onSendStatus("At least one session", false);
            return;
        }

        int nextRow = -1;
        if(isCurrent)
            nextRow = (row + 1 < mTabModel.rowCount()) ? row + 1 : row - 1;

        auto *cw = mChatWidgets.at(wId);
        mChatWidgets.erase(wId);
        ui->swChats->removeWidget(cw);
        delete cw;
        mTabModel.removeRow(row);

        if(isCurrent && nextRow >= 0){
            auto *nextItem = mTabModel.item(nextRow);
            if(nextItem){
                ui->lvTabs->setCurrentIndex(mTabModel.index(nextRow, 0));
                loadItem(nextItem->data().toLongLong());
            }
        }
        saveSettings();
    });
}

ChatWidget* MainWindow::addNewSession(Content &&c)
{
    const Style us = userStyle();
    const Style rs = reasoningStyle();
    const Style cs = contentStyle();
    const QColor bg = backgroundColor();

    auto sessId = c.sess_id;
    auto *cw = new ChatWidget();
    cw->setUserStyle(us);
    cw->setReasoningStyle(rs);
    cw->setContentStyle(cs);
    cw->setBackgroundColor(bg);
    mChatWidgets[sessId] = cw;
    mChatWidgets[sessId]->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    auto *w = mChatWidgets.at(sessId);
    w->addContent(std::move(c));
    auto id = ui->swChats->addWidget(w);
    w->setIndexW(id);
    ui->swChats->setCurrentIndex(id);
    //mTabModel.item(sessId)->setData(sessId);

    connect(cw, &ChatWidget::clearContent, this, [this](int64_t sessId){
        if(mCurrentSessionId != sessId || !mWorker) return;
        if(mWorker->isGen()){
            onSendStatus("Still working. wait...", false);
            return;
        }
        QMetaObject::invokeMethod(mWorker.get(), "clearMessage", Qt::QueuedConnection);
    });

    return cw;
}

Content MainWindow::getNewContent(const QString &capt, const QByteArray &json_messages)
{
    Content c;
    c.sess_id = QDateTime::currentMSecsSinceEpoch() + (int64_t)rand();
    c.caption = capt;
    c.json = json_messages;
    return c;
}

void MainWindow::on_lvTabs_clicked(const QModelIndex &index)
{
    auto *item = mTabModel.itemFromIndex(index);
    if(item){
        auto sessId = item->data().toLongLong();
        if(sessId != mCurrentSessionId){
            if(mWorker && mWorker->isGen()){
                onSendStatus("Still working. wait...", false);
                return;
            }
            loadItem(sessId);
        }
    }
}

void MainWindow::onSendReasoning(QString text)
{
    if(!mChatWidgets.count(mSessionId)) return;
    auto *item = mChatWidgets.at(mSessionId);
    if(item) item->onSendReasoning(text);
}

void MainWindow::onSendContent(QString text)
{
    if(!mChatWidgets.count(mSessionId)) return;
    auto *item = mChatWidgets.at(mSessionId);
    if(item) item->onSendContent(text);
}

void MainWindow::onGenerationFinished()
{
    if(!mChatWidgets.count(mSessionId)) return;
    auto *item = mChatWidgets.at(mSessionId);
    if(item){
        // skip the context sync if it was replaced mid-generation (epoch mismatch)
        if(mWorker->contextEpoch() == mSendEpoch)
            item->content().context = mWorker->context();
        item->generationFinished();
        saveSettings();
    }
    // new session created during generation: load its own (empty) context;
    // if a queued generation is already running, its generateFinished retries this
    if(mCurrentSessionId != mSessionId && mChatWidgets.count(mCurrentSessionId) &&
       !mWorker->isGen())
        loadItem(mCurrentSessionId);
}

void MainWindow::on_pbClearAll_clicked()
{
    if(mWorker && mWorker->isGen()){
        onSendStatus("Still working. wait...", false);
        return;
    }

    if(QMessageBox::question(this, "Clear All",
                             "Delete all sessions?") != QMessageBox::Yes)
        return;

    for(auto &kv: mChatWidgets){
        ui->swChats->removeWidget(kv.second);
        delete kv.second;
    }
    mChatWidgets.clear();
    mTabModel.clear();
    mCurrentSessionId = {};
    mSessionId = {};

    if(mWorker)
        QMetaObject::invokeMethod(mWorker.get(), "clearMessage", Qt::QueuedConnection);

    updateTabs();
    saveSettings();
}

void MainWindow::on_actionUser_Style_triggered()
{
    Style s = userStyle();

    DlgStyle dlg;
    dlg.setStyle(s);
    if(dlg.exec()){
        setUserStyle(dlg.style());
        saveSettings();
    }
}

void MainWindow::on_actionReasonong_Style_triggered()
{
    Style s = reasoningStyle();

    DlgStyle dlg;
    dlg.setStyle(s);
    if(dlg.exec()){
        setReasoningStyle(dlg.style());
        saveSettings();
    }
}

void MainWindow::on_actionContent_Style_triggered()
{
    Style s = contentStyle();

    DlgStyle dlg;
    dlg.setStyle(s);
    if(dlg.exec()){
        setContentStyle(dlg.style());
        saveSettings();
    }
}

void MainWindow::on_actionChat_Background_triggered()
{
    QColorDialog dlg;
    if(dlg.exec()){
        auto c = dlg.currentColor();
        setBackgroundColor(c);
        saveSettings();
    }
}

