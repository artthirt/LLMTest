#ifndef SESSIONSTORE_H
#define SESSIONSTORE_H

#include <QAbstractListModel>
#include <QDateTime>
#include <QDir>
#include <QVector>

struct StoredMsg {
    QString role;
    QString content;
};

struct SessionData {
    int64_t id{};
    QString caption;
    QDateTime updated;
    QByteArray view;                  // ChatView JSON (compact)
    QVector<StoredMsg> context;       // conversation messages
};

// Single source of truth for sessions: per-session atomic JSON files in
// <dir>/<id>.json plus a small <dir>/index.json holding order and last active.
class SessionStore : public QAbstractListModel
{
    Q_OBJECT
public:
    enum Roles { IdRole = Qt::UserRole + 1, UpdatedRole };

    explicit SessionStore(const QString &dirPath, QObject *parent = nullptr);

    // QAbstractItemModel
    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QFlags<Qt::ItemFlag> flags(const QModelIndex &index) const override;

    int rowOf(int64_t id) const;
    int64_t idAtRow(int row) const;
    QString captionAtRow(int row) const;
    QDateTime updated(int64_t id) const;

    int64_t addSession(const QString &caption);
    void renameSession(int64_t id, const QString &caption);
    bool removeSession(int64_t id);
    void clearAll();

    QByteArray viewJson(int64_t id) const;
    QVector<StoredMsg> context(int64_t id) const;

    void saveView(int64_t id, const QByteArray &view);
    void saveContext(int64_t id, const QVector<StoredMsg> &context);
    void saveSession(const SessionData &data);

    int64_t lastActive() const { return mLastActive; }
    void setLastActive(int64_t id);

    bool empty() const { return mSessions.isEmpty(); }
    bool hasIndex() const { return mHasIndex; }

    // one-time migration from a legacy dump (e.g. old INI list)
    void importSessions(const QList<SessionData> &list);

private:
    struct Entry {
        int64_t id{};
        QString caption;
        QDateTime updated;
    };

    QString pathFor(int64_t id) const;
    bool readSessionFile(int64_t id, SessionData &out) const;
    void writeSessionFile(const SessionData &d) const;
    void loadIndex();
    void saveIndex() const;
    int entryRow(int64_t id) const;

    QDir mDir;
    QList<Entry> mSessions;
    int64_t mLastActive{-1};
    bool mHasIndex{false};
};

#endif // SESSIONSTORE_H
