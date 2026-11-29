// Attach to a named GameObject with a Collider. Configure collisions/triggers
// and an active Camera to receive the corresponding native notifications.
// Optional Inspector overrides: speed, targetName, spawnPosition.
float speed = 3.0f;
string targetName = "Target";
Vector3 spawnPosition;
uint subscription = 0;

void Awake()
{
    subscription = Events::subscribe("RoundStarted", "BeginRound");
}

void Start()
{
    // Suspends this callback only, without blocking Update or other scripts.
    Tasks::wait(1.0f);
    Events::emit("RoundStarted");
}

void BeginRound()
{
    GameObject@ target = Scene::find(targetName);
    if (target !is null) target.call("Activate");
    Tasks::after(2.0f, "SaveProgress");
}

void SaveProgress()
{
    // String values allow game-owned schemas; writing persists immediately.
    SaveData::set("round", "started");
}

void CollisionEnter(GameObject@ other)
{
    if (other !is null && other.isAlive()) print("Contact received");
}

void MouseDown()
{
    RayHit@ hit;
    if (Physics::raycast(self.position, Vector3(0, 0, -1), 20.0f, @hit,
                         0xffffffff, false, self))
        print("Hit at distance " + hit.distance);
}

void Activate() { print("Activated"); }

void Destroy()
{
    // Tasks/subscriptions also clean up automatically when this module stops.
    // Do not wait or start new tasks during teardown.
}
