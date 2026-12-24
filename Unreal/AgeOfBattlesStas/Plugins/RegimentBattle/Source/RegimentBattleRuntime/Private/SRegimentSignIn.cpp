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
                        SNew(STextBlock).Text(RegimentBrand::LocalTitle())
                        .Font(FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), 18)).ColorAndOpacity(Gold)
                    ]
                    + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 17)
                    [
                        SNew(STextBlock).Text(RegimentBrand::Motto()).AutoWrapText(true)
                        .Font(FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), 14)).ColorAndOpacity(Secondary)
                    ]
                    + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 14)
                    [
                        SNew(STextBlock).Text(RegimentUiText::ForLanguage(
                            LOCTEXT("Account", "Вход в аккаунт"),
                            LOCTEXT("AccountEnglish", "Sign in to your account")))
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
                        [SNew(STextBlock).Text(RegimentUiText::ForLanguage(
                            LOCTEXT("Identifier", "Почта или имя пользователя"),
                            LOCTEXT("IdentifierEnglish", "Email or username"))).ColorAndOpacity(Paper)]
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
                        [SNew(STextBlock).Text(RegimentUiText::ForLanguage(
                            LOCTEXT("Password", "Пароль"),
                            LOCTEXT("PasswordEnglish", "Password"))).ColorAndOpacity(Paper)]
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
                            [SNew(STextBlock).Text(RegimentUiText::ForLanguage(
                                LOCTEXT("Remember", "Запомнить вход"),
                                LOCTEXT("RememberEnglish", "Keep me signed in"))).ColorAndOpacity(Paper)]
                        ]
                        + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 10)
                        [
                            SNew(SButton).HAlign(HAlign_Center).ContentPadding(FMargin(14, 8))
                            .Text_Lambda([]
                            {
                                return OnlineSession().Admission().Feedback() == EFeedback::Unavailable
                                    ? RegimentUiText::ForLanguage(
                                        LOCTEXT("RetryLogin", "Повторить вход"),
                                        LOCTEXT("RetryLoginEnglish", "Retry sign-in")) : RegimentUiText::ForLanguage(LOCTEXT("SignIn", "Войти"), LOCTEXT("SignInEnglish", "Sign in"));
                            })
                            .IsEnabled(this, &SRegimentSignIn::CanSubmit)
                            .OnClicked(this, &SRegimentSignIn::Submit)
                        ]
                    ]
                    + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 10)
                    [
                        SNew(SButton).HAlign(HAlign_Center).ContentPadding(FMargin(14, 8))
                        .Text(RegimentUiText::ForLanguage(
                            LOCTEXT("Retry", "Повторить проверку"),
                            LOCTEXT("RetryEnglish", "Check again")))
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
                        .Text(RegimentUiText::ForLanguage(
                            LOCTEXT("RetryCredentialRemoval", "Повторить удаление сохранённого входа"),
                            LOCTEXT("RetryCredentialRemovalEnglish", "Retry removing saved sign-in")))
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
                        [AccountLink(RegimentUiText::ForLanguage(
                            LOCTEXT("Register", "Регистрация"),
                            LOCTEXT("RegisterEnglish", "Register")), TEXT("https://wargamesrealms.ru/app/#/register"))]
                        + SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 11, 0)
                        [AccountLink(RegimentUiText::ForLanguage(
                            LOCTEXT("Confirm", "Подтвердить почту"),
                            LOCTEXT("ConfirmEnglish", "Confirm email")), TEXT("https://wargamesrealms.ru/confirm-email"))]
                        + SHorizontalBox::Slot().AutoWidth()
                        [AccountLink(RegimentUiText::ForLanguage(
                            LOCTEXT("Reset", "Сбросить пароль"),
                            LOCTEXT("ResetEnglish", "Reset password")), TEXT("https://wargamesrealms.ru/reset-password"))]
                    ]
                    + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left).Padding(0, 14, 0, 0)
                    [
                        SNew(SButton).Text(RegimentUiText::ForLanguage(
                            LOCTEXT("Quit", "Выйти из игры"),
                            LOCTEXT("QuitEnglish", "Quit game")))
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
        case EPhase::Checking: return RegimentUiText::ForLanguage(
            LOCTEXT("Checking", "Проверяем сохранённый вход…"),
            LOCTEXT("CheckingEnglish", "Checking saved sign-in…"));
        case EPhase::SigningIn: return RegimentUiText::ForLanguage(
            LOCTEXT("SigningIn", "Выполняется вход…"),
            LOCTEXT("SigningInEnglish", "Signing in…"));
        case EPhase::SigningOut: return RegimentUiText::ForLanguage(
            LOCTEXT("SigningOut", "Выполняется выход из аккаунта…"),
            LOCTEXT("SigningOutEnglish", "Signing out…"));
        default: break;
    }
    if (Session.CanRetryCredentialRemoval() && State.Feedback() == EFeedback::LogoutUnconfirmed)
        return RegimentUiText::ForLanguage(
            LOCTEXT("BothFailures", "Не удалось удалить сохранённый вход Windows. Сервер не подтвердил завершение сеанса."),
            LOCTEXT("BothFailuresEnglish", "Windows could not remove the saved sign-in. The server could not confirm sign-out."));
    switch (State.Feedback())
    {
        case EFeedback::LoginRejected: return RegimentUiText::ForLanguage(
            LOCTEXT("Rejected", "Не удалось войти. Проверьте данные и подтверждение почты."),
            LOCTEXT("RejectedEnglish", "Could not sign in. Check your credentials and confirm your email address."));
        case EFeedback::SessionRejected: return RegimentUiText::ForLanguage(
            LOCTEXT("Expired", "Сохранённый вход больше не действует. Войдите снова."),
            LOCTEXT("ExpiredEnglish", "Your saved sign-in has expired. Sign in again."));
        case EFeedback::Throttled: return RegimentUiText::ForLanguage(
            LOCTEXT("Throttled", "Слишком много попыток. Подождите и повторите."),
            LOCTEXT("ThrottledEnglish", "Too many attempts. Wait and try again."));
        case EFeedback::Unavailable: return RegimentUiText::ForLanguage(
            LOCTEXT("Unavailable", "Не удалось связаться с сервером. Проверьте подключение и повторите."),
            LOCTEXT("UnavailableEnglish", "Could not reach the server. Check your connection and try again."));
        case EFeedback::LogoutUnconfirmed: return RegimentUiText::ForLanguage(
            LOCTEXT("LogoutUnconfirmed", "Вы вышли на этом устройстве. Сервер не подтвердил завершение сеанса."),
            LOCTEXT("LogoutUnconfirmedEnglish", "You signed out on this device. The server could not confirm sign-out."));
        default: return Session.CanRetryCredentialRemoval()
            ? RegimentUiText::ForLanguage(
                LOCTEXT("CredentialError", "Не удалось удалить сохранённый вход в диспетчере учётных данных Windows."),
                LOCTEXT("CredentialErrorEnglish", "Could not remove the saved sign-in from Windows Credential Manager."))
            : FText::GetEmpty();
    }
}

#undef LOCTEXT_NAMESPACE
