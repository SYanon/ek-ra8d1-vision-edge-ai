/*
 * Scenario for apps/person_detect: the two example pictures of TensorFlow Lite Micro in front of the
 * simulated camera, the stored test pictures, scalar and Helium kernels.
 */
#include "model_person.h"
#include "scenario.h"

static uint8_t s_picture[2][96 * 96];
static const int s_index[2] = {0, 2};  /* stored inputs that are natural pictures: person, giraffe */

int main (int argc, char ** argv)
{
    /* The stored pictures are network input (pixel - 128). Turn them back into pictures for the camera. */
    for (int n = 0; n < 2; n++)
    {
        for (int i = 0; i < (96 * 96); i++)
        {
            s_picture[n][i] = (uint8_t) (g_model_person_test_input[s_index[n]][i] + 128);
        }
    }

    scenario_begin("scenario person_detect", argc, argv);
    EXPECT_CONSOLE("Engine self-test: scalar OK, Helium OK");

    /* Picture 1 shows a person. The simulated camera enlarges it five times, the application averages
     * 5 x 5 blocks, so the network gets the stored picture back and must give the stored outputs. */
    sim_camera_scene(SIM_SCENE_IMAGE);
    sim_camera_image(s_picture[0], 96);
    frames(60);
    EXPECT_CONSOLE("PERSON");
    EXPECT_CONSOLE("outputs -112 / 110");
    EXPECT(sim_led_state(1));

    /* S1: the scalar kernels must give the same answer. Then back to Helium. */
    sim_button_press(0);
    frames(60);
    EXPECT_CONSOLE("Kernels: scalar");
    EXPECT(sim_led_state(1));
    sim_button_press(0);
    frames(150);                       /* long enough for the rate displays to settle */
    EXPECT_CONSOLE("Kernels: Helium");
    EXPECT(sim_led_state(1));
    shot("person_1_person");

    /* Picture 2 shows a giraffe. */
    sim_camera_image(s_picture[1], 96);
    frames(150);
    EXPECT_CONSOLE("no person");
    EXPECT(!sim_led_state(1));
    shot("person_2_no_person");

    /* The scalar kernels agree on this picture too. */
    sim_button_press(0);
    frames(60);
    EXPECT(!sim_led_state(1));
    sim_button_press(0);

    /* S2: stored test pictures. */
    sim_button_press(1);
    frames(150);
    EXPECT_CONSOLE("Source: test picture 1");
    EXPECT(sim_led_state(1));
    shot("person_3_test_picture");
    sim_button_press(1);
    frames(60);
    EXPECT(!sim_led_state(1));

    sim_console_input("p");
    frames(2);
    EXPECT_CONSOLE("Layer profile");

    /* No camera: the application falls back to the stored pictures. */
    sim_reset();
    sim_camera_present(false);
    app_init();
    frames(30);
    EXPECT_CONSOLE("Camera:");
    EXPECT(sim_led_state(1));
    shot("person_4_no_camera");

    return scenario_end();
}
