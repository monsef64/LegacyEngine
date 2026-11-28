// Import this .as file into project Assets, attach it with Add Component > AngelScript,
// then press Play. Each attachment has its own module and engine-provided self handle.
float speed = 90.0f;

void Awake() { print("AngelScript awake: " + self.getName()); }

void Start()
{
    print("AngelScript started: " + self.getName());
}

void Update(float dt)
{
    self.rotate(0.0f, speed * dt, 0.0f);
}

void Destroy()
{
    print("AngelScript stopped");
}
