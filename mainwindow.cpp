#include "mainwindow.h"
#include "./ui_mainwindow.h"
#include "closebuttondelegate.h"

#include <QDialog>
#include <QFileDialog>
#include <QColorDialog>
#include <QMenu>
#include <QSettings>
#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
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

static QVector<StoredMsg> toStored(const std::vector<common_chat_msg> &v)
{
    QVector<StoredMsg> out;
    out.reserve(int(v.size()));
    for(const auto &m: v)
        out.append(StoredMsg{QString::fromStdString(m.role),
                             QString::fromStdString(m.content)});
    return out;
}

static std::vector<common_chat_msg> fromStored(const QVector<StoredMsg> &v)
{
    std::vector<common_chat_msg> out;
    out.reserve(v.size());
    for(const auto &m: v){
        common_chat_msg msg;
        msg.role = m.role.toStdString();
        msg.content = m.content.toStdString();
        out.push_back(std::move(msg));
    }
    return out;
}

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

    mStore = std::make_unique<SessionStore>(
        QCoreApplication::applicationDirPath() + "/sessions");

    ui->lvTabs->setModel(mStore.get());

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

    ui->lvTabs->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(ui->lvTabs, &QListView::customContextMenuRequested, this, [this](const QPoint &pos){
        const QModelIndex idx = ui->lvTabs->indexAt(pos);
        if(!idx.isValid()) return;

        QMenu menu(this);
        QAction *aRename = menu.addAction("Rename...");
        menu.addSeparator();
        QAction *aClear = menu.addAction("Clear conversation");
        QAction *aClose = menu.addAction("Close");

        const QAction *sel = menu.exec(ui->lvTabs->viewport()->mapToGlobal(pos));
        if(sel == aRename)         promptRenameSession(idx);
        else if(sel == aClear)     clearSession(idx.data(SessionStore::IdRole).toLongLong());
        else if(sel == aClose)     onCloseItemRequested(idx);
    });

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
    if(!mStore || mStore->empty()) return;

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
    auto *cw = ensurePage(mCurrentSessionId);
    if(!cw) return;

    cw->addUser(msg);
    mStore->saveView(mCurrentSessionId, cw->content().json);
}

void MainWindow::on_pbSend_clicked()
{
    sendMessage();
}

void MainWindow::loadSettings()
{
    mDlgConfig.settings()->remove("tabs_list_v");

    if(!mStore->hasIndex()){
        auto tabsList = mDlgConfig.settings()->value("tabs_list_v2").toList();
        if(!tabsList.isEmpty()){
            QList<SessionData> list;
            for(const auto &v: tabsList){
                const auto c = v.value<Content>();
                SessionData d;
                d.id = c.sess_id;
                d.caption = c.caption;
                d.view = c.json;
                d.context = toStored(c.context);
                list.append(d);
            }
            mStore->importSessions(list);

            // one-time backup of the legacy INI, then drop the bloated key
            const QString ini = mDlgConfig.settings()->fileName();
            mDlgConfig.settings()->sync();
            QFile::remove(ini + ".bak");
            QFile::copy(ini, ini + ".bak");
            mDlgConfig.settings()->remove("tabs_list_v2");
            mDlgConfig.settings()->sync();
        }
    }

    parseStyleBa(mDlgConfig.settings()->value("chat_style").toByteArray());

    mDlgConfig.loadSettings();
}

void MainWindow::saveSettings()
{
    mDlgConfig.settings()->setValue("chat_style", styleBa());

    mDlgConfig.saveSettings();
    mDlgConfig.settings()->sync();
}

void MainWindow::parseStyleBa(const QByteArray &ba)
{
    const auto o = QJsonDocument::fromJson(ba).object();
    if(o.isEmpty()) return;

    auto getCol = [](const QJsonObject &j, const char *key, const QColor &def){
        const auto c = QColor(j[QLatin1String(key)].toString());
        return c.isValid() ? c : def;
    };
    auto getStyle = [&](const QJsonObject &j)-> Style{
        Style s;
        s.background = getCol(j, "background", s.background);
        s.textColor  = getCol(j, "textColor",  s.textColor);
        s.bold   = j["bold"].toBool();
        s.italic = j["italic"].toBool();
        return s;
    };

    if(o.contains("user_style")){
        mUserStyle      = getStyle(o["user_style"].toObject());
        mReasoningStyle = getStyle(o["reasoning_style"].toObject());
        mContentStyle   = getStyle(o["content_style"].toObject());
    }
    if(o.contains("background")){
        const auto c = QColor(o["background"].toString());
        if(c.isValid()) mBg = c;
    }
}

QByteArray MainWindow::styleBa() const
{
    auto toJson = [](const Style &s){
        QJsonObject o;
        o["bold"] = s.bold;
        o["italic"] = s.italic;
        o["textColor"] = s.textColor.name();
        o["background"] = s.background.name();
        return o;
    };
    QJsonObject obj;
    obj["user_style"] = toJson(mUserStyle);
    obj["reasoning_style"] = toJson(mReasoningStyle);
    obj["content_style"] = toJson(mContentStyle);
    obj["background"] = mBg.name();
    return QJsonDocument(obj).toJson(QJsonDocument::Compact);
}

void MainWindow::updateTabs()
{
    if(mStore->empty()){
        const int64_t id = mStore->addSession("New Session");
        ui->lvTabs->setCurrentIndex(mStore->index(0, 0));
        loadItem(id);
    }else{
        int row = mStore->rowOf(mStore->lastActive());
        if(row < 0) row = 0;
        ui->lvTabs->setCurrentIndex(mStore->index(row, 0));
        loadItem(mStore->idAtRow(row));
    }
}

void MainWindow::loadItem(int64_t sessId)
{
    auto *cw = ensurePage(sessId);
    if(!cw) return;

    ui->swChats->setCurrentIndex(ui->swChats->indexOf(cw));
    activateWorkerContext(sessId);
    mCurrentSessionId = sessId;
    mStore->setLastActive(sessId);
    freeOtherPages(sessId);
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
    mUserStyle = s;
    for(auto it = mPages.cbegin(); it != mPages.cend(); ++it)
        it.value()->setUserStyle(s);
}

Style MainWindow::userStyle() const { return mUserStyle; }

void MainWindow::setReasoningStyle(const Style &s)
{
    mReasoningStyle = s;
    for(auto it = mPages.cbegin(); it != mPages.cend(); ++it)
        it.value()->setReasoningStyle(s);
}

Style MainWindow::reasoningStyle() const { return mReasoningStyle; }

void MainWindow::setContentStyle(const Style &s)
{
    mContentStyle = s;
    for(auto it = mPages.cbegin(); it != mPages.cend(); ++it)
        it.value()->setContentStyle(s);
}

Style MainWindow::contentStyle() const { return mContentStyle; }

void MainWindow::setBackgroundColor(QColor c)
{
    mBg = c;
    for(auto it = mPages.cbegin(); it != mPages.cend(); ++it)
        it.value()->setBackgroundColor(c);
}

QColor MainWindow::backgroundColor() const { return mBg; }

void MainWindow::on_tbtConfig_clicked()
{
    mDlgConfig.show();
}

void MainWindow::on_pbNewSession_clicked()
{
    DialogSession dlg;
    if(!dlg.exec()) return;

    const int64_t sessId = mStore->addSession(dlg.sessionName());
    ui->lvTabs->setCurrentIndex(mStore->index(mStore->rowCount() - 1, 0));

    mCurrentSessionId = sessId;
    mStore->setLastActive(sessId);
    auto *cw = ensurePage(sessId);
    if(cw)
        ui->swChats->setCurrentIndex(ui->swChats->indexOf(cw));

    // while generating: don't touch worker, context is synced in onGenerationFinished
    if(!mWorker || !mWorker->isGen())
        activateWorkerContext(sessId);
}

void MainWindow::on_lvTabs_doubleClicked(const QModelIndex &index)
{
    promptRenameSession(index);
}

void MainWindow::promptRenameSession(const QModelIndex &index)
{
    if(!index.isValid()) return;

    const int64_t sessId = index.data(SessionStore::IdRole).toLongLong();
    DialogSession dlg(index.data().toString());
    if(dlg.exec()){
        mStore->renameSession(sessId, dlg.sessionName());
        if(auto it = mPages.find(sessId); it != mPages.end() && it.value())
            it.value()->content().caption = dlg.sessionName();
    }
}

void MainWindow::clearSession(int64_t sessId)
{
    if(mWorker && mWorker->isGen()){
        onSendStatus("Still working. wait...", false);
        return;
    }

    mStore->saveView(sessId, {});
    mStore->saveContext(sessId, {});
    if(auto it = mPages.find(sessId); it != mPages.end() && it.value())
        it.value()->clearConversation();
    if(mCurrentSessionId == sessId && mWorker)
        QMetaObject::invokeMethod(mWorker.get(), "clearMessage", Qt::QueuedConnection);
}

void MainWindow::onCloseItemRequested(const QModelIndex &index)
{
    if(!index.isValid()) return;

    const int64_t sessId = index.data(SessionStore::IdRole).toLongLong();
    QTimer::singleShot(10, [this, sessId](){
        const int row = mStore->rowOf(sessId);
        if(row < 0) return;

        if(mWorker && mWorker->isGen()){
            onSendStatus("Still working. wait...", false);
            return;
        }

        const bool isCurrent = (mCurrentSessionId == sessId);
        if(isCurrent && mStore->rowCount() <= 1){
            onSendStatus("At least one session", false);
            return;
        }

        int nextRow = -1;
        if(isCurrent)
            nextRow = (row + 1 < mStore->rowCount()) ? row + 1 : row - 1;

        mStore->removeSession(sessId);
        freePage(sessId);

        if(isCurrent && nextRow >= 0){
            ui->lvTabs->setCurrentIndex(mStore->index(nextRow, 0));
            loadItem(mStore->idAtRow(nextRow));
        }
    });
}

ChatWidget* MainWindow::ensurePage(int64_t sessId)
{
    if(auto it = mPages.constFind(sessId); it != mPages.constEnd())
        return it.value();
    if(mStore->rowOf(sessId) < 0)
        return nullptr;

    auto *cw = new ChatWidget();
    cw->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    cw->addContent(contentFromStore(sessId));
    cw->setUserStyle(mUserStyle);
    cw->setReasoningStyle(mReasoningStyle);
    cw->setContentStyle(mContentStyle);
    cw->setBackgroundColor(mBg);

    const auto pageId = ui->swChats->addWidget(cw);
    cw->setIndexW(pageId);

    mPages.insert(sessId, cw);
    return cw;
}

void MainWindow::freePage(int64_t sessId)
{
    auto it = mPages.find(sessId);
    if(it == mPages.end()) return;
    auto *cw = it.value();
    mPages.erase(it);
    ui->swChats->removeWidget(cw);
    delete cw;
}

void MainWindow::freeOtherPages(int64_t keepId)
{
    const bool gen = mWorker && mWorker->isGen();
    for(auto it = mPages.begin(); it != mPages.end(); ){ 
        if(it.key() != keepId && !(gen && it.key() == mSessionId)){
            auto *cw = it.value();
            it = mPages.erase(it);
            ui->swChats->removeWidget(cw);
            delete cw;
        }else{
            ++it;
        }
    }
}

void MainWindow::activateWorkerContext(int64_t sessId)
{
    if(!mWorker) return;
    mWorker->setContext(fromStored(mStore->context(sessId)));
}

Content MainWindow::contentFromStore(int64_t sessId) const
{
    Content c;
    c.sess_id = sessId;
    c.caption = mStore->captionAtRow(mStore->rowOf(sessId));
    c.json = mStore->viewJson(sessId);
    c.context = fromStored(mStore->context(sessId));
    return c;
}

void MainWindow::on_lvTabs_clicked(const QModelIndex &index)
{
    if(!index.isValid()) return;

    const int64_t sessId = index.data(SessionStore::IdRole).toLongLong();
    if(sessId == mCurrentSessionId) return;

    if(mWorker && mWorker->isGen()){
        onSendStatus("Still working. wait...", false);
        // keep the selection in sync with the session actually shown
        const int row = mStore->rowOf(mCurrentSessionId);
        if(row >= 0)
            ui->lvTabs->setCurrentIndex(mStore->index(row, 0));
        return;
    }
    loadItem(sessId);
}

void MainWindow::onSendReasoning(QString text)
{
    auto it = mPages.find(mSessionId);
    if(it != mPages.end() && it.value()) it.value()->onSendReasoning(text);
}

void MainWindow::onSendContent(QString text)
{
    auto it = mPages.find(mSessionId);
    if(it != mPages.end() && it.value()) it.value()->onSendContent(text);
}

void MainWindow::onGenerationFinished()
{
    const auto it = mPages.constFind(mSessionId);
    if(it != mPages.constEnd() && it.value()){
        auto *item = it.value();
        // skip the context sync if it was replaced mid-generation (epoch mismatch)
        if(mWorker->contextEpoch() == mSendEpoch)
            item->content().context = mWorker->context();
        item->generationFinished();

        SessionData d;
        d.id = mSessionId;
        d.caption = item->content().caption;
        d.view = item->content().json;
        d.context = toStored(item->content().context);
        mStore->saveSession(d);
    }
    // new session created during generation: load its own (empty) context;
    // if a queued generation is already running, its generateFinished retries this
    if(mCurrentSessionId != mSessionId && !mWorker->isGen())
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

    for(auto it = mPages.begin(); it != mPages.end(); ++it){
        ui->swChats->removeWidget(it.value());
        delete it.value();
    }
    mPages.clear();
    mStore->clearAll();
    mCurrentSessionId = {};
    mSessionId = {};

    if(mWorker)
        QMetaObject::invokeMethod(mWorker.get(), "clearMessage", Qt::QueuedConnection);

    updateTabs();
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

