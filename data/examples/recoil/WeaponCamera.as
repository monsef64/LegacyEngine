// Attach beside native Recoil. Define Fire in Project > Input Settings.
Recoil@ recoil;
void Awake() { self.GetComponent(@recoil); }
void Update(float dt)
{
    if (recoil !is null && recoil.isValid() && Input::isButtonPressed("Fire"))
        recoil.trigger(1.0f);
}
