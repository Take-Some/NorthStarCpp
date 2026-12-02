#pragma once

#include <QAction>
#include <QHash>
#include <QMainWindow>
#include <QMenuBar>
#include <QMenu>
#include <QPointer>
#include <QSet>
#include <QStringList>
#include <QVector>

namespace northstarcpp::editor::command_search {

// QAction text uses '&' for mnemonics, '&&' for a literal ampersand and
// a tab for a display-only shortcut suffix.
inline QString label(QString text) {
    text = text.section('\t', 0, 0);
    QString result;
    for (qsizetype i = 0; i < text.size(); ++i) {
        if (text[i] == '&') {
            if (i + 1 == text.size() || text[i + 1] != '&')
                continue;
            ++i;
        }
        result += text[i];
    }
    return result.trimmed();
}

struct Command {
    QPointer<QAction> action;
    QString menuPath;
};

inline void collectMenuPaths(const QMenu* menu, const QString& path,
                             QSet<const QMenu*>& visited, QHash<QAction*, QString>& paths) {
    if (visited.contains(menu))
        return;
    visited.insert(menu);
    for (auto* action : menu->actions()) {
        if (auto* child = action->menu())
            collectMenuPaths(child, path + " > " + label(action->text()), visited, paths);
        else if (!paths.contains(action))
            paths.insert(action, path);
    }
}

inline QVector<Command> catalog(QMainWindow* window) {
    QHash<QAction*, QString> paths;
    QSet<const QMenu*> visited;
    if (auto* bar = qobject_cast<QMenuBar*>(window->menuWidget())) {
        for (auto* action : bar->actions()) {
            if (auto* menu = action->menu())
                collectMenuPaths(menu, label(action->text()), visited, paths);
        }
    }
    // QObject ownership lists each action once, including toolbar-only commands.
    QVector<Command> commands;
    for (auto* action : window->findChildren<QAction*>()) {
        if (!action->isSeparator() && !action->menu() && !label(action->text()).isEmpty())
            commands.append({action, paths.value(action)});
    }
    return commands;
}

inline QStringList terms(const QString& query) {
    return query.simplified().split(' ', Qt::SkipEmptyParts);
}

inline bool matches(const QStringList& terms, const QString& title, const QString& menu,
                    const QString& shortcut, const QString& id) {
    for (const QString& term : terms) {
        if (!title.contains(term, Qt::CaseInsensitive) && !menu.contains(term, Qt::CaseInsensitive) &&
            !shortcut.contains(term, Qt::CaseInsensitive) && !id.contains(term, Qt::CaseInsensitive))
            return false;
    }
    return true;
}

} // namespace northstarcpp::editor::command_search
