#ifndef CHATWIDGET_H
#define CHATWIDGET_H

#include <QWidget>

#include "chatview.h"
#include "llamaworker.h"

namespace Ui {
class ChatWidget;
}

class ChatWidget : public QWidget
{
    Q_OBJECT

public:
    explicit ChatWidget(QWidget *parent = nullptr);
    ~ChatWidget();

    Content& content() { return mContent; }

    void addContent(Content&& c);

    void addUser(const QString &msg);

    void setIndexW(int v) { mIndexW = v; }
    int indexW() const { return mIndexW; }

    void setUserStyle(const Style &s);
    Style userStyle() const;
    void setReasoningStyle(const Style &s);
    Style reasoningStyle() const;
    void setContentStyle(const Style &s);
    Style contentStyle() const;
    void setBackgroundColor(QColor c);
    QColor backgroundColor() const;

    QByteArray toJsonStyleBA() const;
    void setFromJsonStyle(const QByteArray &obj);

    void generationFinished();

    void clearConversation();

public slots:
    void onSendReasoning(QString text);
    void onSendContent(QString text);

private:
    Ui::ChatWidget *ui;
    int mIndexW{-1};

    Content mContent;
    ChatView mChatView;
    int mChatReasoningId{-1};
    int mChatContentId{-1};
};

#endif // CHATWIDGET_H
