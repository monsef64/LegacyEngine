// Attach beside Animator; assign Locomotion.controller in Inspector.
Animator@ animator;
float elapsed = 0.0f;
bool moving = false;

void Awake() { self.GetComponent(@animator); }

void Start()
{
    if (animator is null) return;
    animator.setBool("Grounded", true);
    animator.setInt("Mode", 0);
    animator.setFloat("Speed", 0.0f);
    animator.play("Idle");
}

void Update(float dt)
{
    if (animator is null || !animator.isValid()) return;
    elapsed += dt;
    if (elapsed >= 2.0f)
    {
        elapsed = 0.0f;
        moving = !moving;
        animator.setFloat("Speed", moving ? 2.0f : 0.0f);
    }
}
