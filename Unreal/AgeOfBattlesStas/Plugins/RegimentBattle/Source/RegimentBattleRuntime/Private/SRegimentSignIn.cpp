#include "SRegimentSignIn.h"
#include "RegimentBrand.h"

#include "Framework/Application/SlateApplication.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformProcess.h"
#include "RegimentOnlineSession.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SHyperlink.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "RegimentSignIn"

namespace
{
using namespace RegimentAuth;

constexpr FLinearColor Background(.025f, .030f, .034f);
constexpr FLinearColor Panel(.044f, .050f, .056f);
constexpr FLinearColor Paper(.94f, .91f, .85f);
constexpr FLinearColor Gold(.76f, .61f, .34f);
constexpr FLinearColor Secondary(.72f, .75f, .78f);

TSharedRef<SWidget> AccountLink(const FText& Text, const TCHAR* Url)
{
    return SNew(SHyperlink).Text(Text)
        .OnNavigate_Lambda([Url] { FPlatformProcess::LaunchURL(Url, nullptr, nullptr); });
}
}

void SRegimentSignIn::Construct(const FArguments&)
{
    const FSlateBrush* White = FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"));
    ChildSlot
    [
        SNew(SBorder).BorderImage(White).BorderBackgroundColor(Background).Padding(12)
        .HAlign(HAlign_Center).VAlign(VAlign_Center)
        [
            SNew(SBox).MaxDesiredWidth(560.f)
            [
                SNew(SBorder).BorderImage(White).BorderBackgroundColor(Panel).Padding(28.f)
                [
                    SNew(SVerticalBox)
                    + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 6)
                    [
                        SNew(STextBlock).Text(RegimentBrand::Subtitle())
                        .Font(FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), 13)).ColorAndOpacity(Gold)
                    ]
                    + SVerticalBox::Slot().AutoHeight()
                    [
                        SNew(STextBlock).Text(RegimentBrand::Title()).AutoWrapText(true)
                        .Font(FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), 28)).ColorAndOpacity(Paper)
                    ]
                    + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 7)
                    [
                        SNew(STextBlock).Text(RegimentBrand::RussianTitle())
                        .Font(FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), 18)).ColorAndOpacity(Gold)
                    ]
                    + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 17)
                    [
                        SNew(STextBlock).Text(RegimentBrand::Motto()).AutoWrapText(true)
                        .Font(FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), 14)).ColorAndOpacity(Secondary)
                    ]
                    + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 14)
                    [
                        SNew(STextBlock).Text(LOCTEXT("Account", "Вход в Wargames Realms"))
                        .Font(FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), 15)).ColorAndOpacity(Gold)
                    ]
                    + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 12)
                    [
                        SNew(STextBlock).Text(this, &SRegimentSignIn::Status)
                        .AutoWrapText(true).ColorAndOpacity(Secondary)
                        .Visibility_Lambda([this] { return Status().IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible; })
                    ]
                    + SVerticalBox::Slot().AutoHeight()
                    [
                        SNew(SVerticalBox).Visibility(this, &SRegimentSignIn::FormVisibility)
                        + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 4)
                        [SNew(STextBlock).Text(LOCTEXT("Identifier", "Почта или имя пользователя")).ColorAndOpacity(Paper)]
                        + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 12)
                        [
                            SAssignNew(Identifier, SEditableTextBox)
                            .OnTextCommitted_Lambda([this](const FText&, ETextCommit::Type Commit)
                            {
                                if (Commit == ETextCommit::OnEnter)
                                    FSlateApplication::Get().SetKeyboardFocus(Password);
                            })
                        ]
                        + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 4)
                        [SNew(STextBlock).Text(LOCTEXT("Password", "Пароль")).ColorAndOpacity(Paper)]
                        + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 12)
                        [
                            SAssignNew(Password, SEditableTextBox).IsPassword(true)
                            .OnTextCommitted_Lambda([this](const FText&, ETextCommit::Type Commit)
                            {
                                if (Commit == ETextCommit::OnEnter)
                                    Submit();
                            })
                        ]
                        + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 14)
                        [
                            SNew(SCheckBox)
                            .IsChecked_Lambda([this] { return bRemember ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
                            .OnCheckStateChanged_Lambda([this](ECheckBoxState Value)
                            { bRemember = Value == ECheckBoxState::Checked; })
                            [SNew(STextBlock).Text(LOCTEXT("Remember", "Запомнить вход")).ColorAndOpacity(Paper)]
                        ]
                        + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 10)
                        [
                            SNew(SButton).HAlign(HAlign_Center).ContentPadding(FMargin(14, 8))
                            .Text_Lambda([]
                            {
                                return OnlineSession().Admission().Feedback() == EFeedback::Unavailable
                                    ? LOCTEXT("RetryLogin", "Повторить вход") : LOCTEXT("SignIn", "Войти");
                            })
                            .IsEnabled(this, &SRegimentSignIn::CanSubmit)
                            .OnClicked(this, &SRegimentSignIn::Submit)
                        ]
                    ]
                    + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 10)
                    [
                        SNew(SButton).HAlign(HAlign_Center).ContentPadding(FMargin(14, 8))
                        .Text(LOCTEXT("Retry", "Повторить проверку"))
                        .Visibility_Lambda([]
                        {
                            return OnlineSession().Admission().Phase() == EPhase::RetryCheck
                                ? EVisibility::Visible : EVisibility::Collapsed;
                        })
                        .OnClicked_Lambda([] { OnlineSession().Retry(); return FReply::Handled(); })
                    ]
                    + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 10)
                    [
                        SNew(SButton).HAlign(HAlign_Center).ContentPadding(FMargin(14, 8))
                        .Text(LOCTEXT("RetryCredentialRemoval", "Повторить удаление сохранённого входа"))
                        .Visibility_Lambda([]
                        {
                            return OnlineSession().CanRetryCredentialRemoval()
                                ? EVisibility::Visible : EVisibility::Collapsed;
                        })
                        .OnClicked_Lambda([] { OnlineSession().RetryCredentialRemoval(); return FReply::Handled(); })
                    ]
                    + SVerticalBox::Slot().AutoHeight().Padding(0, 8, 0, 0)
                    [
                        SNew(SHorizontalBox)
                        + SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 11, 0)
                        [AccountLink(LOCTEXT("Register", "Регистрация"), TEXT("https://wargamesrealms.ru/app/#/register"))]
                        + SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 11, 0)
                        [AccountLink(LOCTEXT("Confirm", "Подтвердить почту"), TEXT("https://wargamesrealms.ru/confirm-email"))]
                        + SHorizontalBox::Slot().AutoWidth()
                        [AccountLink(LOCTEXT("Reset", "Сбросить пароль"), TEXT("https://wargamesrealms.ru/reset-password"))]
                    ]
                    + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left).Padding(0, 14, 0, 0)
                    [
                        SNew(SButton).Text(LOCTEXT("Quit", "Выйти из игры"))
                        .OnClicked_Lambda([] { FPlatformMisc::RequestExit(false); return FReply::Handled(); })
                    ]
                ]
            ]
        ]
    ];
}

EVisibility SRegimentSignIn::FormVisibility() const
{
    return OnlineSession().Admission().Phase() == EPhase::SignIn ? EVisibility::Visible : EVisibility::Collapsed;
}

bool SRegimentSignIn::CanSubmit() const
{
    return FormVisibility().IsVisible() && Identifier && Password &&
        !Identifier->GetText().ToString().TrimStartAndEnd().IsEmpty() && !Password->GetText().IsEmpty();
}

FReply SRegimentSignIn::Submit()
{
    if (CanSubmit())
    {
        OnlineSession().SignIn(Identifier->GetText().ToString(), Password->GetText().ToString(), bRemember);
        Password->SetText(FText::GetEmpty());
    }
    return FReply::Handled();
}

FText SRegimentSignIn::Status() const
{
    const auto& Session = OnlineSession();
    const auto& State = Session.Admission();
    switch (State.Phase())
    {
        case EPhase::Checking: return LOCTEXT("Checking", "Проверяем сохранённый вход…");
        case EPhase::SigningIn: return LOCTEXT("SigningIn", "Выполняется вход…");
        case EPhase::SigningOut: return LOCTEXT("SigningOut", "Выполняется выход из аккаунта…");
        default: break;
    }
    if (Session.CanRetryCredentialRemoval() && State.Feedback() == EFeedback::LogoutUnconfirmed)
        return LOCTEXT("BothFailures", "Не удалось удалить сохранённый вход Windows. Сервер не подтвердил завершение сеанса.");
    switch (State.Feedback())
    {
        case EFeedback::LoginRejected: return LOCTEXT("Rejected", "Не удалось войти. Проверьте данные и подтверждение почты.");
        case EFeedback::SessionRejected: return LOCTEXT("Expired", "Сохранённый вход больше не действует. Войдите снова.");
        case EFeedback::Throttled: return LOCTEXT("Throttled", "Слишком много попыток. Подождите и повторите.");
        case EFeedback::Unavailable: return LOCTEXT("Unavailable", "Не удалось связаться с сервером. Проверьте подключение и повторите.");
        case EFeedback::LogoutUnconfirmed: return LOCTEXT("LogoutUnconfirmed", "Вы вышли на этом устройстве. Сервер не подтвердил завершение сеанса.");
        default: return Session.CanRetryCredentialRemoval()
            ? LOCTEXT("CredentialError", "Не удалось удалить сохранённый вход в диспетчере учётных данных Windows.")
            : FText::GetEmpty();
    }
}

#undef LOCTEXT_NAMESPACE
