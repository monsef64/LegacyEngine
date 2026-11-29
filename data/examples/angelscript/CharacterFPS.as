// Attach to the CharacterController owner, NOT the camera child.
// Owner: Transform, CharacterController, capsule Collider, dynamic RigidBody.
// Child: Camera + FPSCamera, local eye height; native FPSCamera handles mouse look.
// Define named actions in Project > Input Settings (see docs/first-person.md).
CharacterController@ controller;

void Awake()
{
    self.GetComponent(@controller);
    if (controller is null)
        print("CharacterFPS requires an existing CharacterController component");
}

void Update(float dt)
{
    // Click Game to capture. Unlock releases native mouse look.
    if (Input::isButtonPressed("CaptureMouse"))
        Input::setMouseLocked(true);
    if (Input::isButtonPressed("ReleaseMouse"))
        Input::setMouseLocked(false);
}

void FixedUpdate(float dt)
{
    if (controller is null || !controller.isValid()) return;

    Vector3 direction;
    if (Input::isButtonDown("MoveForward")) direction.z -= 1.0f;
    if (Input::isButtonDown("MoveBackward")) direction.z += 1.0f;
    if (Input::isButtonDown("MoveLeft")) direction.x -= 1.0f;
    if (Input::isButtonDown("MoveRight")) direction.x += 1.0f;

    // Unit intent in owner-local axes. Native controller normalizes diagonals,
    // applies speed, preserves gravity and handles grounded jumping via physics.
    // Do NOT multiply by dt and do NOT translate the Transform.
    controller.move(direction, Input::isButtonDown("Sprint"));
    if (Input::isButtonPressed("Jump")) controller.jump();
}

void Destroy()
{
    if (controller !is null && controller.isValid()) controller.stop();
    Input::setMouseLocked(false);
}
