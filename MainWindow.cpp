#include "MainWindow.h"
#include <QFile>
#include <QTextStream>

MainWindow::MainWindow(QWidget *parent) : QWidget(parent)
{
    QVBoxLayout *layout = new QVBoxLayout(this);

    listWidget = new QListWidget();
    input = new QLineEdit();

    QPushButton *addBtn = new QPushButton("Ajouter");
    QPushButton *deleteBtn = new QPushButton("Supprimer");
    QPushButton *updateBtn = new QPushButton("Modifier");

    layout->addWidget(listWidget);
    layout->addWidget(input);
    layout->addWidget(addBtn);
    layout->addWidget(deleteBtn);
    layout->addWidget(updateBtn);

    connect(addBtn, &QPushButton::clicked, this, &MainWindow::addItem);
    connect(deleteBtn, &QPushButton::clicked, this, &MainWindow::deleteItem);
    connect(updateBtn, &QPushButton::clicked, this, &MainWindow::updateItem);

    loadData();
}

void MainWindow::loadData()
{
    QFile file("data.txt");
    if(file.open(QIODevice::ReadOnly))
    {
        QTextStream in(&file);
        while(!in.atEnd())
        {
            listWidget->addItem(in.readLine());
        }
        file.close();
    }
}

void MainWindow::saveData()
{
    QFile file("data.txt");
    if(file.open(QIODevice::WriteOnly))
    {
        QTextStream out(&file);
        for(int i = 0; i < listWidget->count(); i++)
        {
            out << listWidget->item(i)->text() << "\n";
        }
        file.close();
    }
}

void MainWindow::addItem()
{
    if(!input->text().isEmpty())
    {
        listWidget->addItem(input->text());
        input->clear();
        saveData();
    }
}

void MainWindow::deleteItem()
{
    delete listWidget->takeItem(listWidget->currentRow());
    saveData();
}

void MainWindow::updateItem()
{
    if(listWidget->currentItem())
    {
        listWidget->currentItem()->setText(input->text());
        input->clear();
        saveData();
    }
}