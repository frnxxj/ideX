#include <ideX/ideX.h>

int main() {
    ideX::ui::Context ctx;
    return ctx.Root()->Add<ideX::ui::Label>("consumer") ? 0 : 1;
}
