#include "sessionstore.h"

#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRandomGenerator>
#include <QSaveFile>
#include <QVariant>
#include <QDebug>

namespace {

constexpr int kFileVersion = 2;
constexpr int kIndexVersion = 1;

QDateTime parseTime(const QJsonValue &v)
{
    const auto t = QDateTime::fromString(v.toString(), Qt::ISODate);
    return t.isValid() ? t : QDateTime::currentDateTime();
}

QJsonArray contextToJson(const QVector<StoredMsg> &ctx)
{
    QJsonArray arr;
    for(const auto &m: ctx){
        QJsonObject o;
        o["role"] = m.role;
        o["content"] = m.content;
        arr.append(o);
    }
    return arr;
}

QVector<StoredMsg> contextFromJson(const QJsonArray &arr)
{
    QVector<StoredMsg> ctx;
    ctx.reserve(arr.size());
    for(const auto &v: arr){
        const auto o = v.toObject();
        StoredMsg m;
        m.role = o["role"].toString();
        m.content = o["content"].toString();
        ctx.append(m);
    }
    return ctx;
}

bool writeJsonAtomic(const QString &path, const QJsonObject &obj)
{
    QSaveFile f(path);
    if(!f.open(QIODevice::WriteOnly | QIODevice::Text)){
        qWarning() << "SessionStore: cannot open" << path << f.errorString();
        return false;
    }
    f.write(QJsonDocument(obj).toJson(QJsonDocument::Compact));
    f.write("\n");
    if(!f.commit()){
        qWarning() << "SessionStore: commit failed" << path << f.errorString();
        return false;
    }
    return true;
}

} // namespace

SessionStore::SessionStore(const QString &dirPath, QObject *parent)
    : QAbstractListModel(parent)
    , mDir(dirPath)
{
    if(!mDir.exists())
        mDir.mkpath(".");
    loadIndex();
}

int SessionStore::rowCount(const QModelIndex &parent) const
{
    if(parent.isValid()) return 0;
    return mSessions.size();
}

QVariant SessionStore::data(const QModelIndex &index, int role) const
{
    if(!index.isValid() || index.row() < 0 || index.row() >= mSessions.size())
        return {};
    const auto &e = mSessions.at(index.row());
    switch(role){
    case Qt::DisplayRole:
        return e.caption;
    case IdRole:
        return QVariant::fromValue(e.id);
    case UpdatedRole:
        return e.updated;
    default:
        return {};
    }
}

QFlags<Qt::ItemFlag> SessionStore::flags(const QModelIndex &index) const
{
    Q_UNUSED(index);
    return Qt::ItemIsSelectable | Qt::ItemIsEnabled;
}

int SessionStore::rowOf(int64_t id) const
{
    return entryRow(id);
}

int64_t SessionStore::idAtRow(int row) const
{
    if(row < 0 || row >= mSessions.size()) return -1;
    return mSessions.at(row).id;
}

QString SessionStore::captionAtRow(int row) const
{
    if(row < 0 || row >= mSessions.size()) return {};
    return mSessions.at(row).caption;
}

QDateTime SessionStore::updated(int64_t id) const
{
    const int row = entryRow(id);
    if(row < 0) return {};
    return mSessions.at(row).updated;
}

int64_t SessionStore::addSession(const QString &caption)
{
    int64_t id = QDateTime::currentMSecsSinceEpoch();
    while(entryRow(id) >= 0 || QFileInfo::exists(pathFor(id)))
        ++id;

    const int row = mSessions.size();
    beginInsertRows({}, row, row);
    mSessions.append(Entry{id, caption, QDateTime::currentDateTime()});
    endInsertRows();

    SessionData d;
    d.id = id;
    d.caption = caption;
    d.updated = mSessions.at(row).updated;
    writeSessionFile(d);

    saveIndex();
    return id;
}

void SessionStore::renameSession(int64_t id, const QString &caption)
{
    const int row = entryRow(id);
    if(row < 0) return;

    mSessions[row].caption = caption;
    mSessions[row].updated = QDateTime::currentDateTime();
    emit dataChanged(index(row, 0), index(row, 0),
                     {Qt::DisplayRole, UpdatedRole});

    SessionData d;
    if(readSessionFile(id, d)){
        d.caption = caption;
        d.updated = mSessions.at(row).updated;
        writeSessionFile(d);
    }
    saveIndex();
}

bool SessionStore::removeSession(int64_t id)
{
    const int row = entryRow(id);
    if(row < 0) return false;

    beginRemoveRows({}, row, row);
    mSessions.removeAt(row);
    endRemoveRows();

    QFile::remove(pathFor(id));

    if(mLastActive == id)
        mLastActive = mSessions.isEmpty() ? -1 : mSessions.first().id;
    saveIndex();
    return true;
}

void SessionStore::clearAll()
{
    const bool wasEmpty = mSessions.isEmpty();
    if(!wasEmpty)
        beginResetModel();
    for(const auto &e: std::as_const(mSessions))
        QFile::remove(pathFor(e.id));
    mSessions.clear();
    mLastActive = -1;
    if(!wasEmpty)
        endResetModel();
    saveIndex();
}

QByteArray SessionStore::viewJson(int64_t id) const
{
    SessionData d;
    if(readSessionFile(id, d)) return d.view;
    return {};
}

QVector<StoredMsg> SessionStore::context(int64_t id) const
{
    SessionData d;
    if(readSessionFile(id, d)) return d.context;
    return {};
}

void SessionStore::saveView(int64_t id, const QByteArray &view)
{
    SessionData d;
    if(!readSessionFile(id, d)){
        d.id = id;
        const int row = entryRow(id);
        if(row >= 0){
            d.caption = mSessions.at(row).caption;
            d.updated = mSessions.at(row).updated;
        }
    }
    d.view = view;
    d.updated = QDateTime::currentDateTime();
    saveSession(d);
}

void SessionStore::saveContext(int64_t id, const QVector<StoredMsg> &context)
{
    SessionData d;
    if(!readSessionFile(id, d)){
        d.id = id;
        const int row = entryRow(id);
        if(row >= 0){
            d.caption = mSessions.at(row).caption;
            d.updated = mSessions.at(row).updated;
        }
    }
    d.context = context;
    d.updated = QDateTime::currentDateTime();
    saveSession(d);
}

void SessionStore::saveSession(const SessionData &data)
{
    const int row = entryRow(data.id);
    if(row < 0) return;

    auto updated = data.updated.isValid() ? data.updated : QDateTime::currentDateTime();

    SessionData d = data;
    d.updated = updated;
    writeSessionFile(d);

    mSessions[row].updated = updated;
    emit dataChanged(index(row, 0), index(row, 0), {UpdatedRole});
    saveIndex();
}

void SessionStore::setLastActive(int64_t id)
{
    if(mLastActive == id) return;
    mLastActive = id;
    saveIndex();
}

void SessionStore::importSessions(const QList<SessionData> &list)
{
    if(list.isEmpty()) return;

    beginResetModel();
    for(const auto &src: list){
        SessionData d = src;
        if(d.id <= 0)
            d.id = QDateTime::currentMSecsSinceEpoch() + QRandomGenerator::global()->bounded(100000);
        while(entryRow(d.id) >= 0) ++d.id;
        if(!d.updated.isValid()) d.updated = QDateTime::currentDateTime();

        mSessions.append(Entry{d.id, d.caption, d.updated});
        writeSessionFile(d);
    }
    if(mLastActive < 0)
        mLastActive = mSessions.first().id;
    endResetModel();
    saveIndex();
}

QString SessionStore::pathFor(int64_t id) const
{
    return mDir.filePath(QString::number(id) + ".json");
}

bool SessionStore::readSessionFile(int64_t id, SessionData &out) const
{
    QFile f(pathFor(id));
    if(!f.open(QIODevice::ReadOnly))
        return false;
    const auto doc = QJsonDocument::fromJson(f.readAll());
    if(!doc.isObject())
        return false;
    const auto o = doc.object();

    out.id = id;
    out.caption = o["caption"].toString();
    out.updated = parseTime(o["updated"]);
    out.view = o.contains("view")
                   ? QJsonDocument(o["view"].toObject()).toJson(QJsonDocument::Compact)
                   : QByteArray();
    out.context = contextFromJson(o["context"].toArray());
    return true;
}

void SessionStore::writeSessionFile(const SessionData &d) const
{
    QJsonObject o;
    o["version"] = kFileVersion;
    o["id"] = QString::number(d.id);
    o["caption"] = d.caption;
    o["updated"] = (d.updated.isValid() ? d.updated : QDateTime::currentDateTime())
                       .toString(Qt::ISODate);
    if(!d.view.isEmpty()){
        const auto v = QJsonDocument::fromJson(d.view).object();
        if(!v.isEmpty())
            o["view"] = v;
    }
    if(!d.context.isEmpty())
        o["context"] = contextToJson(d.context);
    writeJsonAtomic(pathFor(d.id), o);
}

void SessionStore::loadIndex()
{
    mHasIndex = false;
    QFile f(mDir.filePath("index.json"));
    if(!f.open(QIODevice::ReadOnly))
        return;
    const auto doc = QJsonDocument::fromJson(f.readAll());
    if(!doc.isObject())
        return;
    const auto o = doc.object();
    if(o["version"].toInt() != kIndexVersion)
        return;

    mHasIndex = true;
    mLastActive = o["last_active"].toString().toLongLong();

    for(const auto &v: o["sessions"].toArray()){
        const auto s = v.toObject();
        Entry e;
        e.id = s["id"].toString().toLongLong();
        e.caption = s["caption"].toString();
        e.updated = parseTime(s["updated"]);
        if(e.id > 0)
            mSessions.append(e);
    }
}

void SessionStore::saveIndex() const
{
    QJsonArray arr;
    for(const auto &e: std::as_const(mSessions)){
        QJsonObject o;
        o["id"] = QString::number(e.id);
        o["caption"] = e.caption;
        o["updated"] = e.updated.toString(Qt::ISODate);
        arr.append(o);
    }
    QJsonObject o;
    o["version"] = kIndexVersion;
    o["last_active"] = QString::number(mLastActive);
    o["sessions"] = arr;
    writeJsonAtomic(mDir.filePath("index.json"), o);
}

int SessionStore::entryRow(int64_t id) const
{
    for(int i = 0; i < mSessions.size(); ++i){
        if(mSessions.at(i).id == id) return i;
    }
    return -1;
}
