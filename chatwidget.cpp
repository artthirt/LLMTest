#include "chatwidget.h"
#include "dialogconfig.h"
#include "ui_chatwidget.h"

ChatWidget::ChatWidget(QWidget *parent)
    : QWidget(parent)
    , ui(new Ui::ChatWidget)
{
    ui->setupUi(this);

    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);

    auto *v = layout(); //new QVBoxLayout;
    //setLayout(v);
    v->addWidget(&mChatView);
}

ChatWidget::~ChatWidget()
{
    delete ui;
}

void ChatWidget::addContent(Content &&c)
{
    mContent = std::move(c);
    qDebug() << mContent.json;
    if(!mContent.empty()){
        mChatView.setFromJson(mContent.json);
    }
}

void ChatWidget::addUser(const QString &msg)
{
    mChatView.addUser(msg);
    mChatReasoningId = ChatView::NONE_ID;
    mChatContentId = ChatView::NONE_ID;
    mContent.json = mChatView.toJsonBA();
}

void ChatWidget::setUserStyle(const Style &s)
{
    mChatView.setUserStyle(s);
}

Style ChatWidget::userStyle() const
{
    return mChatView.userStyle();
}

void ChatWidget::setReasoningStyle(const Style &s)
{
    mChatView.setReasoningStyle(s);
}

Style ChatWidget::reasoningStyle() const
{
    return mChatView.reasoningStyle();
}

void ChatWidget::setContentStyle(const Style &s)
{
    mChatView.setContentStyle(s);
}

Style ChatWidget::contentStyle() const
{
    return mChatView.contentStyle();
}

void ChatWidget::setBackgroundColor(QColor c)
{
    mChatView.setBackgroundColor(c);
}

QColor ChatWidget::backgroundColor() const
{
    return mChatView.backgroundColor();
}

QByteArray ChatWidget::toJsonStyleBA() const
{
    return mChatView.toJsonStyleBA();
}

void ChatWidget::setFromJsonStyle(const QByteArray &obj)
{
    mChatView.setFromJsonStyle(obj);
}

void ChatWidget::generationFinished()
{
    mChatView.finalize(mChatReasoningId);
    mChatView.finalize(mChatContentId);
    mChatContentId = mChatReasoningId = -1;
    mContent.json = mChatView.toJsonBA();
}

void ChatWidget::clearConversation()
{
    mChatView.clearContent();
    mContent.json = {};
    mContent.context = {};
}

void ChatWidget::onSendReasoning(QString text)
{
    if(mChatReasoningId == ChatView::NONE_ID){
        mChatReasoningId = mChatView.addAgentReasoning(text);
    }else{
        mChatView.setContent(mChatReasoningId, text);
    }
}

void ChatWidget::onSendContent(QString text)
{
    if(mChatContentId == ChatView::NONE_ID){
        mChatContentId = mChatView.addAgentContent(text);
    }else{
        mChatView.setContent(mChatContentId, text);
    }
}

