#include "mainwindow.h"

#include <QApplication>
#include <QMainWindow>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QPlainTextEdit>
#include <QLineEdit>
#include <QSplitter>
#include <QPushButton>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QFileDialog>
#include <QDirIterator>
#include <QFile>
#include <QTextStream>
#include <QRegularExpression>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QFont>
#include <QMessageBox>
#include <QFileInfo>
#include <QElapsedTimer>
#include <QDebug>

// ---------- утилиты ----------

static QString trim(const QString &s) { return s.trimmed(); }

QString MainWindow::readFileUtf8(const QString &path) {
	QFile f(path);
	if (!f.open(QIODevice::ReadOnly)) return {};
	QByteArray data = f.readAll();
	// ѕростейша€ эвристика: если не UTF-8 Ч пробуем CP1251
	QString s = QString::fromUtf8(data);
	if (s.contains(QChar::ReplacementCharacter)) {
		s = QString::fromLocal8Bit(data);
		if (s.contains(QChar::ReplacementCharacter))
			s = QString::fromLatin1(data);
	}
	return s;
}

// ---------- окно ----------

MainWindow::MainWindow(QWidget *parent) : QMainWindow(parent) {
	setWindowTitle("FicDB");
	resize(1400, 900);

	// верхн€€ панель
	auto *top = new QWidget(this);
	auto *topLay = new QHBoxLayout(top);
	rootEdit = new QLineEdit(top);
	rootEdit->setPlaceholderText("Root folder for fanfiction...");
	auto *btnChoose = new QPushButton("Select...", top);
	auto *btnBuild = new QPushButton("Build a tree", top);
	topLay->addWidget(new QLabel("Root:", top));
	topLay->addWidget(rootEdit, 1);
	topLay->addWidget(btnChoose);
	topLay->addWidget(btnBuild);

	// дерево
	tree = new QTreeWidget(this);
	tree->setHeaderLabel("Fanfics and chapters");
	tree->setColumnCount(1);
	tree->setUniformRowHeights(true);

	// просмотр
	view = new QPlainTextEdit(this);
	QFont f("Consolas", 12);
	view->setFont(f);
	view->setReadOnly(true);

	// сплиттер
	auto *split = new QSplitter(Qt::Horizontal, this);
	split->addWidget(tree);
	split->addWidget(view);
	split->setStretchFactor(0, 1);
	split->setStretchFactor(1, 3);
	split->setSizes({ 400, 1000 });

	auto *central = new QWidget(this);
	auto *lay = new QVBoxLayout(central);
	lay->addWidget(top);
	lay->addWidget(split, 1);
	setCentralWidget(central);

	connect(btnChoose, &QPushButton::clicked, this, [this] {
		QString d = QFileDialog::getExistingDirectory(this, "Select the root folder");
		if (!d.isEmpty()) rootEdit->setText(d);
	});
	connect(btnBuild, &QPushButton::clicked, this, &MainWindow::chooseRootAndBuild);
	connect(tree, &QTreeWidget::itemClicked, this, &MainWindow::onTreeItemClicked);
}

void MainWindow::chooseRootAndBuild() {
	QString d = rootEdit->text().trimmed();
	if (d.isEmpty()) {
		d = QFileDialog::getExistingDirectory(this, "Select the root folder");
		if (d.isEmpty()) return;
		rootEdit->setText(d);
	}
	rootPath = d;
	buildTree();
}

// ---------- обход и парсинг ----------

void MainWindow::scanFolder(const QString &dir) {
	QDirIterator it(dir, QStringList() << "*.txt",
		QDir::Files, QDirIterator::Subdirectories);
	while (it.hasNext()) {
		QString path = it.next();
		Fic f = parseFic(path);
		if (!f.chapters.isEmpty() || !f.title.isEmpty()) {
			fics.push_back(f);
		}
	}
}

// –азбор шапки и глав.
MainWindow::Fic MainWindow::parseFic(const QString &path) {
	Fic f;
	f.filePath = path;
	QString text = readFileUtf8(path);
	if (text.isEmpty()) return f;

	// ---- 1. ќтдел€ем шапку: всЄ до первой строки с "==========" ----
	QRegularExpression chapterRe(QStringLiteral("^\\s*={10}\\s*(.+?)\\s*={10}\\s*$"),
		QRegularExpression::MultilineOption);
	QRegularExpressionMatch first = chapterRe.match(text);
	int headerEnd = first.hasMatch() ? first.capturedStart() : text.size();
	QString header = text.left(headerEnd);

	// ---- 2. ѕарсим шапку ----
	// строки между "*****" Ч заголовок + ссылка
	QRegularExpression starLine(QStringLiteral("^\\*{10,}\\s*$"),
		QRegularExpression::MultilineOption);
	QRegularExpressionMatch sm = starLine.match(header);
	if (sm.hasMatch()) {
		int start = sm.capturedEnd();
		int end = header.indexOf(starLine, start);
		QString block = (end >= 0) ? header.mid(start, end - start)
			: header.mid(start);
		QStringList lines = block.split('\n', Qt::SkipEmptyParts);
		if (lines.size() >= 1) f.title = trim(lines[0]);
		if (lines.size() >= 2) {
			QString u = trim(lines[1]);
			if (u.startsWith("http")) f.url = u;
		}
	}

	// пол€ " люч: значение" Ч ищем построчно
	QRegularExpression fieldRe(QStringLiteral("^\\s*(Orientation|Author|Fandom|Rating|Length|Number of parts|Status|Tags|Description|Notes)\\s*:\\s*(.*)$"));

	QStringList lines = header.split('\n');
	bool inDescription = false, inNotes = false;
	for (int i = 0; i < lines.size(); ++i) {
		QString line = lines[i];
		QRegularExpressionMatch m = fieldRe.match(line);
		if (m.hasMatch()) {
			QString key = m.captured(1);
			QString val = m.captured(2);
			inDescription = (key == "Description");
			inNotes = (key == "Notes");
			if (key == "Orientation") f.orientation = val;
			else if (key == "Author")        f.authors = val.split(',', Qt::SkipEmptyParts);
			else if (key == "Fandom")       f.fandoms = val.split(',', Qt::SkipEmptyParts);
			else if (key == "Rating")      f.rating = val;
			else if (key == "Length")       f.sizeInfo = val;
			else if (key == "Status")       f.status = val;
			else if (key == "Tags")        f.tags = val.split(',', Qt::SkipEmptyParts);
			else if (key == "Description")     f.description = val;
			else if (key == "Notes")   f.notes = val;
			continue;
		}
		// многострочные ќписание / ѕримечани€
		if (inDescription && !trim(line).isEmpty()) {
			f.description += "\n" + line;
		}
		else if (inNotes && !trim(line).isEmpty()) {
			f.notes += "\n" + line;
		}
		else if (trim(line).isEmpty()) {
			inDescription = inNotes = false;
		}
	}
	// нормализуем списки
	for (auto &s : f.authors) s = trim(s);
	for (auto &s : f.fandoms) s = trim(s);
	for (auto &s : f.tags)    s = trim(s);
	f.authors.removeAll({});
	f.fandoms.removeAll({});
	f.tags.removeAll({});

	// ---- 3. ѕарсим главы ----
	// находим все заголовки глав и режем текст между ними
	QVector<QRegularExpressionMatch> matches;
	auto it = chapterRe.globalMatch(text);
	while (it.hasNext()) matches.push_back(it.next());

	for (int i = 0; i < matches.size(); ++i) {
		int start = matches[i].capturedEnd();
		// конец Ч начало следующей главы или конец файла
		int end = (i + 1 < matches.size()) ? matches[i + 1].capturedStart()
			: text.size();
		Chapter ch;
		ch.title = trim(matches[i].captured(1));
		ch.text = text.mid(start, end - start).trimmed();
		ch.startLine = 0;
		f.chapters.push_back(ch);
	}

	return f;
}

// ---------- дерево ----------

void MainWindow::buildTree() {
	if (rootPath.isEmpty()) return;
	tree->clear();
	itemToFic.clear();
	itemToChapter.clear();
	fics.clear();

	QElapsedTimer *dummy = nullptr; // (заглушка, чтобы не т€нуть QElapsedTimer)
	Q_UNUSED(dummy);

	scanFolder(rootPath);

	for (int i = 0; i < fics.size(); ++i) {
		const Fic &f = fics[i];
		auto *ficItem = new QTreeWidgetItem(tree);
		QString label = f.title.isEmpty() ? QFileInfo(f.filePath).fileName() : f.title;
		if (!f.authors.isEmpty())
			label += " Ч " + f.authors.join(", ");
		ficItem->setText(0, label);
		ficItem->setToolTip(0, f.filePath);
		itemToFic[ficItem] = i;

		for (int j = 0; j < f.chapters.size(); ++j) {
			auto *chItem = new QTreeWidgetItem(ficItem);
			chItem->setText(0, f.chapters[j].title);
			itemToChapter[chItem] = j;
		}
	}
	tree->expandToDepth(0);

	// сохран€ем оглавление р€дом с exe
	saveIndexJson(QDir(QCoreApplication::applicationDirPath()).filePath("index.json"));

	view->setPlainText(QString("Ready.\nFanfncs: %1\nFiles processed: %2\nRoot: %3")
		.arg(fics.size()).arg(fics.size()).arg(rootPath));
}

// ---------- клик по дереву ----------

void MainWindow::onTreeItemClicked(QTreeWidgetItem *item, int) {
	if (!item) return;

	if (itemToChapter.contains(item)) {
		auto *parent = item->parent();
		if (!parent || !itemToFic.contains(parent)) return;
		const Fic &f = fics[itemToFic[parent]];
		const Chapter &ch = f.chapters[itemToChapter[item]];
		view->setPlainText(ch.text);
		view->moveCursor(QTextCursor::Start);
		return;
	}

	if (itemToFic.contains(item)) {
		const Fic &f = fics[itemToFic[item]];
		QStringList out;
		out << ("=== " + f.title + " ===");
		if (!f.url.isEmpty())   out << f.url;
		out << "";
		if (!f.orientation.isEmpty()) out << "Orientation: " + f.orientation;
		if (!f.authors.isEmpty())     out << "Author: " + f.authors.join(", ");
		if (!f.fandoms.isEmpty())     out << "Fandom: " + f.fandoms.join(", ");
		if (!f.rating.isEmpty())      out << "Rating: " + f.rating;
		if (!f.sizeInfo.isEmpty())    out << "Length: " + f.sizeInfo;
		if (!f.status.isEmpty())      out << "Status: " + f.status;
		if (!f.tags.isEmpty())        out << "Tags: " + f.tags.join(", ");
		out << "";
		out << "Description:";
		out << f.description;
		if (!f.notes.isEmpty()) {
			out << "";
			out << "Notes:";
			out << f.notes;
		}
		out << "";
		out << QString("Chapters: %1").arg(f.chapters.size());
		out << ("File: " + f.filePath);
		view->setPlainText(out.join("\n"));
		view->moveCursor(QTextCursor::Start);
	}
}

// ---------- JSON-оглавление ----------

QJsonObject MainWindow::Fic::toJson() const {
	QJsonObject o;
	o["file"] = filePath;
	o["title"] = title;
	o["url"] = url;
	o["orientation"] = orientation;
	o["rating"] = rating;
	o["size"] = sizeInfo;
	o["status"] = status;
	o["description"] = description;
	o["notes"] = notes;
	o["authors"] = QJsonArray::fromStringList(authors);
	o["fandoms"] = QJsonArray::fromStringList(fandoms);
	o["tags"] = QJsonArray::fromStringList(tags);
	QJsonArray chArr;
	for (const Chapter &c : chapters) {
		QJsonObject co;
		co["title"] = c.title;
		co["length"] = c.text.size();
		chArr.append(co);
	}
	o["chapters"] = chArr;
	return o;
}

void MainWindow::saveIndexJson(const QString &path) {
	QJsonArray arr;
	for (const Fic &f : fics) arr.append(f.toJson());
	QJsonObject root;
	root["root"] = rootPath;
	root["fics"] = arr;
	QFile f(path);
	if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return;
	f.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
}

void MainWindow::loadIndexJson(const QString &path) {
	Q_UNUSED(path);
	// оставлено как задел на будущее: при старте можно перечитывать index.json
	// вместо повторного сканировани€.
}
