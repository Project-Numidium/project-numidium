#ifndef CONCLUSIONPAGE_HPP
#define CONCLUSIONPAGE_HPP

#include "ui_conclusionpage.h"

namespace Wizard
{
    class MainWizard;

    class ConclusionPage : public QWizardPage, private Ui::ConclusionPage
    {
        Q_OBJECT
    public:
        ConclusionPage(QWidget* parent);

        int nextId() const override;
        bool isComplete() const override;

    private:
        void showResult(bool success);

        MainWizard* mWizard;
        bool mImporting = false;

    protected:
        void initializePage() override;
    };

}

#endif // CONCLUSIONPAGE_HPP
