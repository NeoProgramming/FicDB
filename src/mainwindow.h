#pragma once

#include <QMainWindow>
#include <QStringList>
#include <QMap>
#include <QJsonObject>

class QTreeWidget;
class QTreeWidgetItem;
class QPlainTextEdit;
class QLineEdit;

class MainWindow : public QMainWindow {
	Q_OBJECT
public:
	explicit MainWindow(QWidget *parent = nullptr);

private slots:
	void chooseRootAndBuild();
	void onTreeItemClicked(QTreeWidgetItem *item, int column);

private:
	struct Chapter {
		QString title;
		QString text;          // полный текст главы
		int startLine = 0;     // позиция в файле (для навигации)
	};
	struct Fic {
		QString filePath;
		QString title;
		QString url;
		QStringList authors;
		QStringList fandoms;
		QString rating;
		QString sizeInfo;
		QString status;
		QStringList tags;
		QString description;
		QString notes;
		QString orientation;
		QVector<Chapter> chapters;
		QJsonObject toJson() const;
	};

	// --- UI ---
	QTreeWidget     *tree = nullptr;
	QPlainTextEdit  *view = nullptr;
	QLineEdit       *rootEdit = nullptr;

	// --- Data ---
	QString        rootPath;
	QVector<Fic>   fics;
	QMap<QTreeWidgetItem*, int> itemToFic;     // item -> индекс фанфика
	QMap<QTreeWidgetItem*, int> itemToChapter; // item -> индекс главы (для глав)

	// --- Pipeline ---
	void buildTree();
	void scanFolder(const QString &dir);
	Fic  parseFic(const QString &path);
	static QString readFileUtf8(const QString &path);
	void saveIndexJson(const QString &path);
	void loadIndexJson(const QString &path);
};
