#pragma once

#include "layout/layout.hh"

#include <QObject>
#include <QString>

#include <functional>

namespace vt::storage { class LayoutStore; }

namespace vt::net {

// The server's copy of the pages. Every terminal (the server's own screen and
// remote ones) saves through here; it persists the layout and announces it so
// the other terminals switch to the new pages.
class LayoutHub : public QObject {
    Q_OBJECT

public:
    explicit LayoutHub(layout::Layout layout, storage::LayoutStore *store = nullptr, QObject *parent = nullptr);

    const layout::Layout &layout() const { return layout_; }

    // `origin` identifies who saved, so they are not told about their own save.
    bool save(const layout::Layout &layout, QString *error, const void *origin);
    // The store's style (Store Settings -> Screens -> Style): the pages'
    // theme switched to it (Layout::useStyle), kept and sent to every
    // screen. `builtIn`: the style's starter theme.
    // `before`: done to the pages first, in the same save (Layout::keepEditedPages).
    bool useStyle(const QString &id, const layout::Theme &builtIn,
                  const std::function<void(layout::Layout &)> &before = {});
    bool refreshStyle(const layout::Theme &builtIn);   // Layout::refreshStyle, kept and sent

signals:
    void layoutChanged(const vt::layout::Layout &layout, const void *origin);

private:
    layout::Layout layout_;
    storage::LayoutStore *store_;
};

} // namespace vt::net
