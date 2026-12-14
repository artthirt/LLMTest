#include "closebuttondelegate.h"

#include <QPainter>
#include <QEvent>
#include <QMouseEvent>
#include <QPalette>
#include <qabstractitemview.h>
#include <QToolTip>

CloseButtonDelegate::CloseButtonDelegate(QObject *parent): QStyledItemDelegate(parent)
{
    auto *view = qobject_cast<QAbstractItemView *>(parent);

    if (view)
    {
        view->setMouseTracking(true);
        view->viewport()->setMouseTracking(true);
    }
}

void CloseButtonDelegate::paint(QPainter *painter, const QStyleOptionViewItem &option,
                                const QModelIndex &index) const
{
    QStyledItemDelegate::paint(painter, option, index);

    painter->save();

    bool hovered = (index == mHoveredIndex);

    QRect buttonRect = closeButtonRect(option);

    QPalette pal = qApp->palette();

    painter->setPen(Qt::NoPen);
    if(!hovered){
        painter->setBrush(Qt::NoBrush); //pal.color(QPalette::Button));
    }else{
        auto col = pal.color(QPalette::Window);
        col.setAlpha(40);
        painter->setBrush(col);
    }

    painter->drawRoundedRect(buttonRect, 4, 4);

    // kebab dots (painted, no font dependency)
    QColor dotCol = Qt::white;
    if(!hovered) dotCol.setAlpha(150);
    painter->setPen(Qt::NoPen);
    painter->setBrush(dotCol);
    const qreal cx = buttonRect.center().x();
    const qreal cy = buttonRect.center().y();
    for(qreal dy : {-5.0, 0.0, 5.0})
        painter->drawEllipse(QPointF(cx, cy + dy), 1.6, 1.6);

    painter->restore();
}

bool CloseButtonDelegate::editorEvent(QEvent *event, QAbstractItemModel *model,
                                      const QStyleOptionViewItem &option, const QModelIndex &index)
{
    auto *view = qobject_cast<QAbstractItemView *>(parent());

    if (event->type() == QEvent::MouseButtonRelease){
        auto *mouseEvent = static_cast<QMouseEvent *>(event);

        if (mouseEvent->button() == Qt::LeftButton &&
            closeButtonRect(option).contains(
                mouseEvent->position().toPoint()))
        {
            QRect r = closeButtonRect(option);
            QPoint gpos = view
                ? view->viewport()->mapToGlobal(QPoint(r.center().x(), r.bottom() + 2))
                : mouseEvent->globalPosition().toPoint();
            emit menuRequested(index, gpos);
            return true;
        }
    }

    if (!view)
        return false;

    if (event->type() == QEvent::MouseMove)
    {
        auto *mouseEvent = static_cast<QMouseEvent *>(event);

        QModelIndex hovered;

        if (closeButtonRect(option).contains(
                mouseEvent->position().toPoint()))
        {
            hovered = index;
        }

        if (hovered != mHoveredIndex){
            QModelIndex previous = mHoveredIndex;
            mHoveredIndex = hovered;

            if (previous.isValid())
                view->viewport()->update(
                    view->visualRect(previous));

            if (mHoveredIndex.isValid())
                view->viewport()->update(
                    view->visualRect(mHoveredIndex));
        }

        return false;
    }

    return false;
}

bool CloseButtonDelegate::helpEvent(QHelpEvent *event, QAbstractItemView *view, const QStyleOptionViewItem &option, const QModelIndex &index)
{
    if (closeButtonRect(option).contains(event->pos()))
    {
        QToolTip::showText(event->globalPos(), tr("Session menu"), view);
        return true;
    }

    return QStyledItemDelegate::helpEvent(
        event, view, option, index);
}

QRect CloseButtonDelegate::closeButtonRect(const QStyleOptionViewItem &option) const
{
    constexpr int buttonSize = 20;
    constexpr int margin = 4;

    return QRect(
        option.rect.right() - buttonSize - margin,
        option.rect.center().y() - buttonSize / 2,
        buttonSize,
        buttonSize
        );
}