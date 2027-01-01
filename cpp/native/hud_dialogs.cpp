// Dialogs over everything else: loading a race, a problem, and signing in.
#include <SDL3/SDL_stdinc.h>

#include "hud.hpp"
#include "hud_style.hpp"

namespace f1::native {

namespace {

bool beginDialog(const char* name, bool shouldBeOpen, float width) {
  if (shouldBeOpen && !ImGui::IsPopupOpen(name)) ImGui::OpenPopup(name);
  const ImVec2 screen = ImGui::GetIO().DisplaySize;
  ImGui::SetNextWindowPos({screen.x / 2, screen.y / 2}, ImGuiCond_Always, {0.5f, 0.5f});
  ImGui::SetNextWindowSize({width, 0});
  if (!ImGui::BeginPopupModal(name, nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings)) return false;
  if (shouldBeOpen) return true;
  ImGui::CloseCurrentPopup();
  ImGui::EndPopup();
  return false;
}

}  // namespace

void Hud::drawDialogs(App& app) {
  if (beginDialog("Loading", app.isLoading() && !app.loadingTitle.empty(), 420)) {
    const Progress progress = app.service().progress();
    label(app.loadingTitle, 16);
    label(progress.stage, 12, ink(kMuted));
    bar(396, 8, float(progress.percent / 100), ink(kRed), ink(0xff6b5e));
    ImGui::PushTextWrapPos(0);
    label("First load of an uncached Grand Prix takes ~20–60s; cached runs open in seconds.", 11, ink(kMuted));
    ImGui::PopTextWrapPos();
    ImGui::EndPopup();
  }
  if (beginDialog("Problem", !app.problem.empty() && !app.isLoading(), 420)) {
    ImGui::PushTextWrapPos(0);
    label(app.problem, 13);
    ImGui::PopTextWrapPos();
    if (ImGui::Button("OK", {80, 0})) app.problem.clear();
    mark("problem ok");
    ImGui::EndPopup();
  }
  drawSignIn(app);
}

void Hud::drawSignIn(App& app) {
  if (!beginDialog("Sign in", isSignInOpen_, 380)) return;
  label("F1TV / FastF1 Sign-In", 16);
  ImGui::PushTextWrapPos(0);
  label(app.account.text, 12, ink(kMuted));
  if (!app.service().canSignIn()) label("This server is not on your computer and its address is not https, so your password will not be sent to it.", 12, ink(kAmber));
  ImGui::SetNextItemWidth(-1);
  ImGui::InputTextWithHint("##username", "F1 Account Email", username_.data(), username_.size());
  mark("username");
  ImGui::SetNextItemWidth(-1);
  const bool isEntered = ImGui::InputTextWithHint("##password", "Password (never stored on disk)", password_.data(), password_.size(), ImGuiInputTextFlags_Password | ImGuiInputTextFlags_EnterReturnsTrue);
  mark("password");
  if (!app.signInProblem.empty()) label(app.signInProblem, 12, ink(app.isSigningIn() ? kMuted : 0xff6b6b));
  ImGui::PopTextWrapPos();

  const bool wasSigningIn = app.isSigningIn();
  const auto forgetPassword = [this] { SDL_memset(password_.data(), 0, password_.size()); };
  if (ImGui::Button("Close")) {
    isSignInOpen_ = false;
    forgetPassword();
  }
  mark("sign in close");
  ImGui::SameLine();
  ImGui::BeginDisabled(wasSigningIn || !app.service().canSignIn() || !username_[0] || !password_[0]);
  if (ImGui::Button("Sign In") || (isEntered && username_[0] && password_[0] && !wasSigningIn)) {
    app.signIn(username_.data(), password_.data());
    forgetPassword();
  }
  mark("sign in send");
  ImGui::EndDisabled();
  // The app clears the text when it worked
  if (!app.isSigningIn() && app.account.isReady && isSignInSent_ && app.signInProblem.empty()) isSignInOpen_ = false;
  isSignInSent_ = app.isSigningIn();
  ImGui::EndPopup();
}

}  // namespace f1::native
