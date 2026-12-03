#include "ui_language.h"
#include "compile_profiles.h"
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSignalBlocker>
#include <QVBoxLayout>

namespace gams {
void editCompileProfiles(QWidget* parent, QComboBox& profiles, int firstUser, const QStringList& currentQuality,
                         const QVariantMap& currentPlan, bool validPlan) {
    constexpr int qualityRole = Qt::UserRole, planRole = Qt::UserRole + 1;
    QDialog dialog(parent);
    dialog.setWindowTitle(uiText("编辑编译方案"));
    auto* layout = new QVBoxLayout(&dialog);
    auto* list = new QListWidget;
    list->setObjectName("profileList");
    layout->addWidget(list);
    for (int i = 0; i < profiles.count(); ++i) {
        auto* item = new QListWidgetItem(profiles.itemText(i), list);
        item->setData(qualityRole, profiles.itemData(i));
        item->setData(planRole, profiles.itemData(i, planRole));
    }
    auto* name = new QLineEdit;
    name->setObjectName("profileEditName");
    auto* form = new QFormLayout;
    form->addRow(uiText("方案名称"), name);
    layout->addLayout(form);
    auto* actions = new QHBoxLayout;
    layout->addLayout(actions);
    auto button = [&](const QString& title, const QString& id) {
        auto* b = new QPushButton(title);
        b->setObjectName(id);
        b->setAutoDefault(false);
        actions->addWidget(b);
        return b;
    };
    auto* duplicate = button(uiText("复制方案"), "duplicateProfile");
    auto* replace = button(uiText("用当前 F9 设置更新"), "replaceProfile");
    auto* remove = button(uiText("移除"), "deleteProfile");
    auto* issue = new QLabel;
    layout->addWidget(issue);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    auto* confirm = buttons->button(QDialogButtonBox::Ok);
    confirm->setText(uiText("使用所选方案"));
    buttons->button(QDialogButtonBox::Cancel)->setText(uiText("取消"));
    layout->addWidget(buttons);
    auto availableName = [&](QListWidgetItem* item) {
        const QString candidate = name->text().trimmed();
        if (item && list->row(item) < firstUser) return true;
        if (profiles.findData(candidate, profileKeyRole) >= 0) return false;
        const auto matches = list->findItems(candidate, Qt::MatchExactly | Qt::MatchCaseSensitive);
        return !candidate.isEmpty() && (matches.isEmpty() || (matches.size() == 1 && matches.first() == item));
    };
    auto commitName = [&](QListWidgetItem* item) {
        if (item && list->row(item) >= firstUser && availableName(item)) item->setText(name->text().trimmed());
    };
    auto validateName = [&] {
        const bool valid = availableName(list->currentItem());
        issue->setText(name->text().trimmed().isEmpty() ? uiText("请输入方案名称。") : uiText("此方案名称已被使用。"));
        issue->setVisible(!valid);
        confirm->setEnabled(valid);
        duplicate->setEnabled(valid && (list->currentRow() != 0 || validPlan));
        replace->setEnabled(valid && validPlan && list->currentRow() >= firstUser);
    };
    QObject::connect(list, &QListWidget::currentItemChanged, &dialog, [&](QListWidgetItem* current, QListWidgetItem* prior) {
        commitName(prior);
        if (!current) return;
        const int row = list->row(current);
        const QSignalBlocker block(name);
        name->setText(list->item(row)->text());
        name->setReadOnly(row < firstUser);
        remove->setEnabled(row >= firstUser);
        validateName();
    });
    QObject::connect(name, &QLineEdit::textChanged, &dialog, validateName);
    QObject::connect(duplicate, &QPushButton::clicked, &dialog, [&] {
        commitName(list->currentItem());
        const int row = list->currentRow();
        const auto* source = list->currentItem();
        const auto base = source->text() + uiText(" 副本");
        QString title = base;
        for (int suffix = 2; !list->findItems(title, Qt::MatchExactly).isEmpty(); ++suffix)
            title = base + " " + QString::number(suffix);
        auto* copy = new QListWidgetItem(title, list);
        copy->setData(qualityRole, row == 0 ? QVariant(currentQuality) : source->data(qualityRole));
        // Built-ins reset all four stages. Older user profiles may control only VIS and LIGHT.
        if (row == 0) copy->setData(planRole, currentPlan);
        else if (row < firstUser) copy->setData(planRole, QVariantMap{{"csg", "normal"}, {"bsp", "normal"}});
        else copy->setData(planRole, source->data(planRole));
        list->setCurrentItem(copy);
        name->setFocus();
        name->selectAll();
    });
    QObject::connect(replace, &QPushButton::clicked, &dialog, [&] {
        list->currentItem()->setData(qualityRole, currentQuality);
        list->currentItem()->setData(planRole, currentPlan);
        issue->setText(uiText("已暂存当前 F9 设置。"));
        issue->show();
    });
    QObject::connect(remove, &QPushButton::clicked, &dialog, [&] {
        const int row = list->currentRow();
        list->setCurrentRow(row - 1);
        delete list->takeItem(row);
    });
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        commitName(list->currentItem());
        dialog.accept();
    });
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    list->setCurrentRow(profiles.currentIndex());
    if (dialog.exec() != QDialog::Accepted) return;
    {
        const QSignalBlocker block(&profiles);
        while (profiles.count() > firstUser) profiles.removeItem(profiles.count() - 1);
        for (int i = firstUser; i < list->count(); ++i) {
            const auto* item = list->item(i);
            profiles.addItem(item->text(), item->data(qualityRole));
            profiles.setItemData(i, item->data(planRole), planRole);
        }
        profiles.setCurrentIndex(-1);
    }
    profiles.setCurrentIndex(list->currentRow());
}
}
