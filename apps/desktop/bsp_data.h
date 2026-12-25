#pragma once
#include "ui_language.h"
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonObject>
#include <QTableWidget>

namespace gams {
inline void initBspTable(QTableWidget& table, const char* name) {
    table.setObjectName(name);
    table.verticalHeader()->hide();
    table.setAlternatingRowColors(true);
    table.setColumnCount(4);
    table.setHorizontalHeaderLabels({uiText("数据块"), uiText("偏移量"), uiText("字节数"), uiText("记录数")});
    table.horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    table.setEditTriggers(QAbstractItemView::NoEditTriggers);
}

inline void fillBspTable(QTableWidget& table, const QJsonArray& rows) {
    table.setRowCount(int(rows.size()));
    int row = 0;
    for (const auto value : rows) {
        const auto record = value.toObject();
        int column = 0;
        for (auto key : {"name", "offset", "bytes", "records"})
            table.setItem(row, column++, new QTableWidgetItem(record[key].toVariant().toString()));
        ++row;
    }
}
} // namespace gams
