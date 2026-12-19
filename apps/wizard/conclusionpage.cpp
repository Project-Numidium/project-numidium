#include "conclusionpage.hpp"

#include <QDebug>

#include "mainwizard.hpp"

Wizard::ConclusionPage::ConclusionPage(QWidget* parent)
    : QWizardPage(parent)
{
    mWizard = qobject_cast<MainWizard*>(parent);

    setupUi(this);
    setPixmap(QWizard::WatermarkPixmap, QPixmap(QStringLiteral(":/images/intropage-background.png")));
    connect(mWizard, &MainWizard::importFinished, this, &ConclusionPage::showResult);
}

void Wizard::ConclusionPage::initializePage()
{
    const bool retailDisc = field(QStringLiteral("installation.retailDisc")).toBool();

    if (!mWizard->mError && (retailDisc || field(QStringLiteral("installation.import-settings")).toBool()))
    {
        // The importer writes numidium.cfg. Finish must wait for the wizard to read it back.
        mImporting = true;
        textLabel->setText(tr("Importing settings from Morrowind.ini..."));
        mWizard->runSettingsImporter();
        return;
    }

    showResult(!mWizard->mError);
}

bool Wizard::ConclusionPage::isComplete() const
{
    return !mImporting;
}

void Wizard::ConclusionPage::showResult(bool success)
{
    mImporting = false;
    emit completeChanged();
    if (success)
    {
        if (field(QStringLiteral("installation.retailDisc")).toBool())
        {
            textLabel->setText(
                tr("<html><head/><body><p>The Project Numidium Wizard successfully installed Morrowind on your "
                   "computer.</p></body></html>"));
        }
        else
        {
            textLabel->setText(
                tr("<html><head/><body><p>The Project Numidium Wizard successfully modified your existing Morrowind "
                   "installation.</body></html>"));
        }
    }
    else
    {
        textLabel->setText(
            tr("<html><head/><body><p>The Project Numidium Wizard failed to install Morrowind on your computer.</p>"
               "<p>Please report any bugs you might have encountered to our "
               "<a href=\"https://gitlab.com/house-aeternus/project-numidium/-/issues\">bug tracker</a>.<br/>Make sure to include the "
               "installation log.</p><br/></body></html>"));
    }
}

int Wizard::ConclusionPage::nextId() const
{
    return -1;
}
