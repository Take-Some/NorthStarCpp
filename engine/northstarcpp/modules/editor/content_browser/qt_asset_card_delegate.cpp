#include "qt_asset_card_delegate.hpp"
#include <QAbstractItemView>
#include <QColor>
#include <QFont>
#include <QFontMetrics>
#include <QIcon>
#include <QImage>
#include <QPainter>
#include <QStyle>
#include <QTextLayout>
#include <QVariant>
#include <algorithm>

namespace northstarcpp::editor {
namespace {
constexpr int outerGap=6;
constexpr int innerGap=8;
constexpr int titleHeight=36;
constexpr int stripeHeight=5;

// A multi-line title is laid out, clipped, and ellipsized. It never extends
// beyond its own area or over the metadata footer.
void drawTitle(QPainter* painter,QRect const& bounds,QString const& title) {
    QFont font=painter->font();
    font.setBold(true);
    font.setPixelSize(13);
    QFontMetrics fm(font);
    painter->setFont(font);
    painter->setPen(QColor("#e9eff7"));
    QTextLayout layout(title,font);
    layout.beginLayout();
    int y=0;
    int const lines=bounds.height()/18;
    for(int i=0;i<lines;++i) {
        auto line=layout.createLine();
        if(!line.isValid())break;
        line.setLineWidth(bounds.width());
        if(line.height()<=0)break;
        auto const start=line.textStart();
        auto const used=line.textLength();
        QString part=title.mid(start,used).trimmed();
        if(i==lines-1 && start+used<title.size())
            part=fm.elidedText(title.mid(start).trimmed(),
                               Qt::ElideRight,bounds.width());
        if(part.isEmpty())break;
        painter->drawText(QRect(bounds.left(),bounds.top()+y,
                                bounds.width(),std::min(18,bounds.height()-y)),
                          Qt::AlignLeft|Qt::AlignVCenter,part);
        y+=18;
    }
    layout.endLayout();
}
}
AssetCardDelegate::AssetCardDelegate(QObject* parent):QStyledItemDelegate(parent) {}
void AssetCardDelegate::setPreviewSize(int value) {
    value=std::clamp(value,80,240);
    compact_=value<=112;
    cell_width_=std::clamp(value+(compact_?48:56),144,296);
    preview_height_=compact_?std::max(55,value-30):std::min(value-12,220);
}
QSize AssetCardDelegate::sizeHint(QStyleOptionViewItem const&,
                                 QModelIndex const&) const {
    return cellSize();
}
void AssetCardDelegate::paint(QPainter* painter,
                             QStyleOptionViewItem const& option,
                             QModelIndex const& index) const {
    if(!index.isValid())return;
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing,true);
    painter->setRenderHint(QPainter::SmoothPixmapTransform,true);
    // Hard cell boundary: even maliciously long names cannot overlap a
    // neighboring card. 12px gutters preserve hover/selection outlines.
    painter->setClipRect(option.rect);
    QRect const card=option.rect.adjusted(outerGap,outerGap,-outerGap,-outerGap);
    if(card.width()<=2*innerGap || card.height()<preview_height_+50) {
        painter->restore();
        return;
    }
    bool const selected=option.state.testFlag(QStyle::State_Selected);
    bool const hovered=option.state.testFlag(QStyle::State_MouseOver);
    QColor outline=selected?QColor("#64b5ec"):
                   hovered?QColor("#526c85"):QColor("#364456");
    painter->setBrush(QColor(selected?"#25384b":hovered?"#273140":"#202734"));
    painter->setPen(QPen(outline,selected?2:1));
    painter->drawRoundedRect(card,7,7);

    int const inset=compact_?6:innerGap;
    int const spacing=compact_?4:7;
    QRect const previewBox(card.left()+inset,card.top()+inset,
                           card.width()-2*inset,preview_height_);
    painter->setPen(Qt::NoPen);
    painter->setBrush(QColor("#151d29"));
    painter->drawRoundedRect(previewBox,5,5);

    // Actual asset preview takes priority; embedded folder artwork and
    // unrenderable asset type icons remain independent decorations.
    QImage picture=qvariant_cast<QImage>(index.data(asset_card_roles::preview_image));
    if(picture.isNull()) {
        QIcon icon=qvariant_cast<QIcon>(index.data(Qt::DecorationRole));
        if(!icon.isNull())
            picture=icon.pixmap(QSize(256,256)).toImage();
    }
    if(!picture.isNull()) {
        auto const inner=previewBox.adjusted(9,9,-9,-9);
        QSize fitted=picture.size();
        fitted.scale(inner.size(),Qt::KeepAspectRatio);
        if(fitted.width()>0 && fitted.height()>0) {
            QRect target(QPoint(0,0),fitted);
            target.moveCenter(inner.center());
            painter->save();
            painter->setClipRect(previewBox.adjusted(2,2,-2,-2));
            painter->drawImage(target,picture);
            painter->restore();
        }
    }

    // Source-control status is already cached in the item model; never run
    // Git, stat() or filesystem operations inside the paint hot path.
    QString const git=index.data(asset_card_roles::git_status).toString();
    if(git.size()>=2 && git!="  ") {
        bool const untracked=git=="??";
        bool const staged=!untracked && git.at(0)!=' ';
        QString const letter=untracked?"?":
            git.contains('D')?"D":git.contains('R')?"R":
            git.contains('A')?"A":git.contains('M')?"M":"!";
        QColor const tone=untracked?QColor("#7f8fa4"):
                          staged?QColor("#479f80"):QColor("#c4a358");
        QRect marker(previewBox.right()-26,previewBox.top()+6,22,20);
        painter->setPen(Qt::NoPen);
        painter->setBrush(tone);
        painter->drawRoundedRect(marker,4,4);
        painter->setPen(QColor("#101824"));
        QFont badgeFont=painter->font();
        badgeFont.setBold(true);
        badgeFont.setPixelSize(12);
        painter->setFont(badgeFont);
        painter->drawText(marker,Qt::AlignCenter,letter);
    }

    QColor accent=qvariant_cast<QColor>(index.data(asset_card_roles::accent_color));
    if(!accent.isValid())accent=QColor("#718198");
    QRect const stripe(previewBox.left(),previewBox.bottom()+spacing,
                       previewBox.width(),compact_?3:stripeHeight);
    painter->fillRect(stripe,accent);

    QRect const titleBox(stripe.left(),stripe.bottom()+spacing,
                         stripe.width(),compact_?18:titleHeight);
    painter->save();
    painter->setClipRect(titleBox);
    drawTitle(painter,titleBox,index.data(asset_card_roles::title).toString());
    painter->restore();

    QRect const metadata(titleBox.left(),titleBox.bottom()+3,
                         titleBox.width(),17);
    QFont font=painter->font();
    font.setBold(false);
    font.setPixelSize(11);
    painter->setFont(font);
    QFontMetrics fm(font);
    painter->setPen(QColor("#a4b6c9"));
    QString const detail=fm.elidedText(
        index.data(asset_card_roles::subtitle).toString(),
        Qt::ElideRight,metadata.width());
    painter->drawText(metadata,Qt::AlignVCenter|Qt::AlignLeft,detail);
    painter->restore();
}
} // namespace northstarcpp::editor
