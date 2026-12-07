#include "loginwindow.h"

#include "presentation/presentationhelpers.h"

#include <QMessageBox>
#include <QPushButton>
#include <QKeyEvent>

LoginWindow::LoginWindow(QWidget *parent)
	: QDialog(parent),
	ui(new Ui::LoginWindow)
{
	ui->setupUi(this);

	setWindowModality(Qt::WindowModal);
	setAttribute(Qt::WA_DeleteOnClose);

	connect(ui->buttonBox->button(QDialogButtonBox::Ok), &QPushButton::clicked, this,
		[this]()
		{
			if (!PresentationHelpers::confirmCredentials(
                    ui->usernameLineEdit->text(),
                    ui->passwordLineEdit->text(),
                    this
                ))
				return;
			emit login(ui->usernameLineEdit->text(), ui->passwordLineEdit->text(), ui->saveLoginDetailCheckBox->isChecked());
			accept();
		}
	);

	connect(ui->passwordVisibleCheckBox, &QCheckBox::checkStateChanged, this,
		[this](Qt::CheckState state)
		{
			ui->passwordLineEdit->setEchoMode(state == Qt::Checked ? QLineEdit::Normal : QLineEdit::Password);
		}
	);
}

LoginWindow::~LoginWindow()
{
	delete ui;
}

void LoginWindow::setDetail(const QString& username, const QString& password)
{
	ui->usernameLineEdit->setText(username);
	ui->passwordLineEdit->setText(password);
}

void LoginWindow::keyPressEvent(QKeyEvent *event)
{
	if (event->key() == Qt::Key_Enter || event->key() == Qt::Key_Return)
		ui->buttonBox->button(QDialogButtonBox::Ok)->click();
	else if (event->key() == Qt::Key_Escape)
		reject();
	else
		QDialog::keyPressEvent(event);
}
