#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QWidget>
#include <QListWidget>
#include <QPushButton>
#include <QVBoxLayout>
#include <QLineEdit>

class MainWindow : public QWidget
{
    Q_OBJECT

public:
    MainWindow(QWidget *parent = nullptr);

private:
    QListWidget *listWidget;
    QLineEdit *input;

    void loadData();
    void saveData();

private slots:
    void addItem();
    void deleteItem();
    void updateItem();
};

#endif