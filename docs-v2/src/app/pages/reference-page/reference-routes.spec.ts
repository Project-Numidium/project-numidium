import { TestBed } from '@angular/core/testing';
import { provideRouter } from '@angular/router';
import { RouterTestingHarness } from '@angular/router/testing';
import { routes } from '../../app.routes';
import { ReferencePath } from '../../models/specification';
import { SpecService } from '../../services/spec-service';

describe('Reference routes', () => {
  let harness: RouterTestingHarness;

  beforeEach(async () => {
    TestBed.configureTestingModule({ providers: [provideRouter(routes)] });
    harness = await RouterTestingHarness.create();
  });

  async function visit(path: string) {
    await harness.navigateByUrl(path);
    await harness.fixture.whenStable();
    return harness.routeNativeElement!.querySelector('main')!;
  }

  it('combines Colors documentation with linked signatures and parameter descriptions', async () => {
    const main = await visit('/reference/namespaces/Colors');
    expect(main.querySelector('h1')?.textContent).toBe('Colors');
    expect(main.querySelector('a[href="/reference/namespaces/Colors#FromHSL"]')).toBeTruthy();
    expect(main.querySelector('#FromHSL a[href="/reference/datatypes/Color"]')).toBeTruthy();
    expect(main.querySelector('#FromHSL .signature')?.textContent?.trim()).toBe('Colors:FromHSL(h: number, s: number, l: number): Color');
    expect(main.querySelector('#FromHSL dd')?.textContent).toContain('Hue in degrees');
    expect(main.querySelector('#FromHSL pre')?.textContent).toContain('hovered');
    expect(main.textContent).not.toMatch(/(Docs|Member|Parameter)::/);
    expect(main.querySelector('#FromRGB dd')?.textContent).toBe('Red intensity.');
    expect(main.querySelector('#FromRGB')?.textContent).not.toContain('components range from');
  });

  it('displays Lua global annotations in the corresponding fields', async () => {
    const main = await visit('/reference/globals/lua');
    const convert = main.querySelector('#tonumber')!;
    expect(convert.querySelectorAll('dd')[1].textContent).toContain('2 to 36');
    expect(convert.querySelector('p.comment')?.textContent).toContain('nil if conversion fails');
    expect(convert.textContent).not.toMatch(/@param|@return/);
  });

  it('renders inherited links, enum items, overloads and missing references', async () => {
    const image = await visit('/reference/classes/ImageLabel');
    expect(image.querySelector('details a[href="/reference/classes/Widget#Name"]')).toBeTruthy();
    const alignment = await visit('/reference/enums/Alignment');
    expect(alignment.querySelector('#Center code')?.textContent).toContain('Numidium.Enum.Alignment.Center');
    const math = await visit('/reference/libraries/math');
    expect(math.querySelectorAll('#random .signature').length).toBe(3);
    const missing = await visit('/reference/enums/Colors');
    expect(missing.textContent).toContain('Reference not found');
  });

  it('links to the Morrowind interface and supports previous bookmarks', async () => {
    const ui = await visit('/reference/namespaces/UI');
    expect(ui.querySelector('a[href="/reference/interfaces/MorrowindUI"]')).toBeTruthy();
    const theme = await visit('/reference/namespaces/MorrowindUI');
    expect(theme.querySelector('a[href="/reference/interfaces/Button"]')).toBeTruthy();
    const button = await visit('/reference/classes/Button');
    expect(button.querySelector('h1')?.textContent).toBe('Button');
  });

  it('renders every declaration and resolves its generated member links', async () => {
    await visit('/');
    const spec = TestBed.inject(SpecService);
    const links = harness.routeNativeElement!.querySelectorAll<HTMLAnchorElement>('app-sidebar a[href^="/reference/"]');
    expect(links.length).toBeGreaterThan(0);
    for (const link of links) {
      const declaration = spec.GetDeclarationByName(link.pathname.split('/').pop()!)!;
      expect(link.pathname).toBe(ReferencePath(declaration));
      const main = await visit(link.pathname);
      expect(main.querySelector('h1')?.textContent).toContain(declaration.name);
      for (const anchor of main.querySelectorAll<HTMLAnchorElement>('article .summary-list a[href*="#"]')) {
        if (anchor.pathname === link.pathname) expect(main.querySelector(anchor.hash)).toBeTruthy();
      }
    }
  }, 30000);
});
